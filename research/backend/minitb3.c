/* minitb3.c — 链接版: taken 出口 patch 成块间直跳
 *
 * guest 乒乓: A(add/jne→B) ↔ B(jmp→A) — 每迭代 2 次块切换
 * 出入口 ABI: 进块 push r15/装载 vreg; 出口 存 vreg + mov rax,<next_pc> + ret
 * dispatcher: C 循环 { 哈希查找 → (miss 翻译) → 调用块, rax=下一 guest pc }
 *
 * gcc -O2 -o minitb minitb.c
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <x86intrin.h>
#include <sys/mman.h>
#include <unistd.h>

static const uint8_t guest[] = {
    0x48,0xC7,0xC1,0x00,0xE1,0xF5,0x05,        /* 0x00 mov rcx,100M */
    0x48,0x83,0xC0,0x01,                        /* 0x07 add rax,1    */
    0x48,0x83,0xC1,0xFF,                        /* 0x0b add rcx,-1   */
    0x75,0x01,                                  /* 0x0f jne 0x12     */
    0xC3,                                       /* 0x11 ret (STOP)   */
    0xEB,0xF3,                                  /* 0x12 jmp 0x07     */
};
#define N_ITER 100000000UL

/* ---- decode (minijit 子集) ---- */
enum { G_MOV_RI, G_ADD_RI, G_JNE, G_JMP, G_RET };
typedef struct { uint8_t id, len, reg; uint64_t imm; int32_t rel; } Dec;
static int dec1(const uint8_t *p, Dec *d) {
    memset(d, 0, sizeof *d);
    uint8_t rex = 0; int n = 0;
    if ((p[n] & 0xF0) == 0x40) rex = p[n++];
    uint8_t op = p[n++];
    if (op == 0x75) { d->id=G_JNE; d->rel=(int8_t)p[n++]; d->len=n; return 0; }
    if (op == 0xEB) { d->id=G_JMP; d->rel=(int8_t)p[n++]; d->len=n; return 0; }
    if (op == 0xC3) { d->id=G_RET; d->len=n; return 0; }
    uint8_t m = p[n++], reg = ((m>>3)&7)|((rex&4)?8:0), rm = m&7;
    if (op == 0xC7 && reg == 0) { d->id=G_MOV_RI; d->reg=rm;
        d->imm=(uint32_t)(p[n]|p[n+1]<<8|p[n+2]<<16|(uint32_t)p[n+3]<<24); d->len=n+4; return 0; }
    if (op == 0x83 && reg == 0) { d->id=G_ADD_RI; d->reg=rm; d->imm=(int8_t)p[n]; d->len=n+1; return 0; }
    return -1;
}

/* ---- IR: 仅块体操作; 块终止单独描述 ---- */
enum { I_IMM, I_ADD };
typedef struct { uint8_t op, dst; int64_t imm; } IROp;
static IROp ir[16]; static int ir_n;
static uint32_t g_stub_fall, g_stub_taken; static uint64_t g_pc_taken;
static uint8_t cc_v;                            /* 懒 flags: 结果所在 vreg */

/* ---- 出入口帧: v0=rax v1=rcx ---- */
/* 变体B: 无帧, vreg 驻留 rbx/r12 */

/* ---- 块终止 ---- */
enum { END_JNE, END_JMP, END_STOP };
typedef struct { uint8_t kind; uint64_t pc_taken, pc_fall; } BlockEnd;

/* ---- 发射 ---- */
static uint8_t code[512]; static int cn;
static void B(uint8_t b){code[cn++]=b;}
static void I64(uint64_t x){memcpy(code+cn,&x,8);cn+=8;}
static int hreg(uint8_t v){ return v==0?3 : v==1?12 : -1; }  /* rbx, r12 */

static void stub(uint64_t next_pc) {           /* 出口桩: rax=next; ret (零存取) */
    B(0x48);B(0xB8); I64(next_pc);
    B(0xC3);
}

/* ---- TB 缓存 ---- */
typedef struct TB { uint64_t pc; void *host; struct TB *next;
    uint32_t stub_fall, stub_taken; uint64_t pc_taken; } TB;
#define HB 1024
static TB tbpool[16]; static int ntb, ntrans;
static TB *htab[HB];
static unsigned hb(uint64_t pc){ return (unsigned)((pc*0x9E3779B97F4A7C15ULL)>>54) & (HB-1); }
static TB *tb_find(uint64_t pc){
    for (TB *t = htab[hb(pc)]; t; t = t->next) if (t->pc==pc) return t;
    return 0;
}

static void *tb_translate(uint64_t pc) {
    ir_n = 0; cc_v = 0; cn = 0;
    BlockEnd end = { END_STOP, 0, 0 };
    /* lift: 块体 + 终止 */
    uint64_t cur = pc;
    while (cur < sizeof guest) {
        Dec d;
        if (dec1(guest+cur, &d) < 0) { printf("?? at %lx\n",(unsigned long)cur); exit(1); }
        uint64_t next = cur + d.len;
        switch (d.id) {
        case G_MOV_RI: ir[ir_n++] = (IROp){I_IMM, d.reg, d.imm}; cc_v = 0; break;
        case G_ADD_RI: ir[ir_n++] = (IROp){I_ADD, d.reg, d.imm}; cc_v = d.reg; break;
        case G_JNE: end.kind=END_JNE; end.pc_taken=next+d.rel; end.pc_fall=next; cur=next; goto emit;
        case G_JMP: end.kind=END_JMP; end.pc_taken=next+d.rel; cur=next; goto emit;
        case G_RET: end.kind=END_STOP; cur=next; goto emit;
        }
        cur = next;
    }
emit:
    /* 无 prologue: vreg 已在 rbx/r12 */
    /* body */
    for (int i = 0; i < ir_n; i++) {
        IROp *o = &ir[i];
        { int h=hreg(o->dst); uint8_t rx=(h&8)?0x49:0x48;
        if (o->op == I_IMM) { B(rx);B(0xC7);B(0xC0|(h&7));
            int32_t v=(int32_t)o->imm; memcpy(code+cn,&v,4); cn+=4; }
        else { B(rx);B(0x83);B(0xC0|(h&7)); B((uint8_t)o->imm); } }
    }
    /* 终止 + 出口桩 */
    if (end.kind == END_JNE) {
        int h = hreg(cc_v); uint8_t rx=(h&8)?0x49:0x48;
        B(rx);B(0x83);B(0xF8|(h&7));B(0x00);                 /* cmp r,0        */
        B(0x75); int hole = cn; B(0x00);                     /* jne rel8 占位  */
        g_stub_fall = cn; stub(end.pc_fall);
        int tstart = cn; g_stub_taken = cn; g_pc_taken = end.pc_taken;
        stub(end.pc_taken);
        code[hole] = (uint8_t)(tstart - (hole + 1));         /* 回填 rel8      */
    } else if (end.kind == END_JMP) {
        g_stub_taken = cn; g_pc_taken = end.pc_taken; g_stub_fall = 0;
        stub(end.pc_taken);
    } else {
        g_stub_fall = cn; g_stub_taken = 0;
        stub(0);
    }
    void *page = mmap(NULL, 4096, PROT_READ|PROT_WRITE|PROT_EXEC,
                      MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    if (getenv("DUMP")) { fprintf(stderr,"[tb %lx] %d bytes:",(unsigned long)pc,cn);
        for(int i=0;i<cn;i++) fprintf(stderr," %02x",code[i]); fprintf(stderr,"\n"); }
    memcpy(page, code, cn);
    ntrans++;
    return page;
}

static TB *tb_get(uint64_t pc) {
    TB *t = tb_find(pc);
    if (t) return t;
    t = &tbpool[ntb++];
    t->pc = pc; t->host = tb_translate(pc);
    t->stub_fall = g_stub_fall; t->stub_taken = g_stub_taken; t->pc_taken = g_pc_taken;
    { unsigned i = hb(pc); t->next = htab[i]; htab[i] = t; }
    return t;
}

int main(void) {
    uint64_t pc = 0, tsc0, tsc1;
    uint64_t switches = 0;
    uint64_t g_rax, g_rcx;
    __asm__ volatile("xor %%ebx, %%ebx" ::: "rbx");           /* guest rax=0 */
    /* 预翻译可达块, 链接所有 taken 出口: mov rax,imm64;ret → jmp rel32 */
    tb_get(0x00); tb_get(0x07); tb_get(0x12); tb_get(0x11);
    for (int i = 0; i < ntb; i++) {
        TB *t = &tbpool[i];
        if (!t->stub_taken) continue;
        TB *tgt = tb_find(t->pc_taken);
        uint8_t *p = (uint8_t*)t->host + t->stub_taken;
        p[0] = 0xE9;
        *(int32_t*)(p+1) = (int32_t)((uint8_t*)tgt->host - (p + 5));
        for (int k = 5; k < 11; k++) p[k] = 0x90;
    }
    TB *t0 = tb_get(0);                    /* 预翻译避免计入 */
    tsc0 = __rdtsc();
    pc = ((uint64_t(*)(void))t0->host)();  /* 显式进入入口块 */
    switches++;
    while (pc) {
        TB *tb = tb_find(pc) ? tb_find(pc) : tb_get(pc);
        pc = ((uint64_t(*)(void))tb->host)();
        switches++;
    }
    tsc1 = __rdtsc();
    printf("翻译 %d 块, 执行 %lu 次块切换\n", ntrans, (unsigned long)switches);
    __asm__ volatile("mov %%rbx, %0\n\tmov %%r12, %1" : "=r"(g_rax), "=r"(g_rcx) :: "rbx","r12");
    printf("rax=%lu (期望 %lu), rcx=%lu\n",
           (unsigned long)g_rax, (unsigned long)N_ITER, (unsigned long)g_rcx);
    printf("链接后纯块间循环: %.2f TSC/迭代 (TSC %lu / %lu 迭代)\n", (double)(tsc1-tsc0)/(double)N_ITER, (unsigned long)(tsc1-tsc0), (unsigned long)N_ITER); printf("等效切换成本: %.1f 周期/次 (TSC %lu / %lu)\n",
           (double)(tsc1-tsc0)/(2.0*N_ITER), (unsigned long)(tsc1-tsc0), (unsigned long)switches);
    return 0;
}
