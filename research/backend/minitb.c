/* minitb.c — TB 块切换成本基线 (未链接)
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
static uint8_t cc_v;                            /* 懒 flags: 结果所在 vreg */

/* ---- 出入口帧: v0=rax v1=rcx ---- */
static uint64_t vframe[4];

/* ---- 块终止 ---- */
enum { END_JNE, END_JMP, END_STOP };
typedef struct { uint8_t kind; uint64_t pc_taken, pc_fall; } BlockEnd;

/* ---- 发射 ---- */
static uint8_t code[512]; static int cn;
static void B(uint8_t b){code[cn++]=b;}
static void I64(uint64_t x){memcpy(code+cn,&x,8);cn+=8;}
static int hreg(uint8_t v){ return v==0?0 : v==1?1 : -1; }

static void stub(uint64_t next_pc) {           /* 出口桩: 存帧; rax=next; ret */
    B(0x49);B(0x89);B(0x44);B(0x27);B(0x00);   /* [r15]  = rax */
    B(0x49);B(0x89);B(0x4C);B(0x27);B(0x08);   /* [r15+8]= rcx */
    B(0x41);B(0x5D);                           /* pop r15 (恢复 C ABI) */
    B(0x48);B(0xB8); I64(next_pc);             /* mov rax, next_pc */
    B(0xC3);
}

/* ---- TB 缓存 ---- */
typedef struct TB { uint64_t pc; void *host; struct TB *next; } TB;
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
    /* prologue */
    B(0x41);B(0x55);                                         /* push r15        */
    B(0x49);B(0xBF); I64((uintptr_t)vframe);                 /* r15 = frame     */
    B(0x49);B(0x8B);B(0x44);B(0x27);B(0x00);                 /* rax = [r15]     */
    B(0x49);B(0x8B);B(0x4C);B(0x27);B(0x08);                 /* rcx = [r15+8]   */
    /* body */
    for (int i = 0; i < ir_n; i++) {
        IROp *o = &ir[i];
        if (o->op == I_IMM) { B(0x48);B(0xC7);B(0xC0+hreg(o->dst));
            int32_t v=(int32_t)o->imm; memcpy(code+cn,&v,4); cn+=4; }
        else { int h=hreg(o->dst); B(0x48);B(0x83);B(0xC0+h); B((uint8_t)o->imm); }
    }
    /* 终止 + 出口桩 */
    if (end.kind == END_JNE) {
        int h = hreg(cc_v);
        B(0x48);B(0x83);B(0xF8+h);B(0x00);                   /* cmp r,0        */
        B(0x75); int hole = cn; B(0x00);                     /* jne rel8 占位  */
        stub(end.pc_fall);
        int tstart = cn;
        stub(end.pc_taken);
        code[hole] = (uint8_t)(tstart - (hole + 1));         /* 回填 rel8      */
    } else if (end.kind == END_JMP) {
        stub(end.pc_taken);
    } else {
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
    { unsigned i = hb(pc); t->next = htab[i]; htab[i] = t; }
    return t;
}

int main(void) {
    uint64_t pc = 0, tsc0, tsc1;
    uint64_t switches = 0;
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
    printf("rax=%lu (期望 %lu), rcx=%lu\n",
           (unsigned long)vframe[0], (unsigned long)N_ITER, (unsigned long)vframe[1]);
    printf("块切换成本: %.1f 周期/次 (TSC %lu / %lu)\n",
           (double)(tsc1-tsc0)/switches, (unsigned long)(tsc1-tsc0), (unsigned long)switches);
    return 0;
}
