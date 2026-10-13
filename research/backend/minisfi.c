/* minisfi.c — SFI 最小实现: 沙箱布局 + 掩码发射 + 攻击演示 + 开销实测
 *
 * 演示 1 (安全): guest 计算出指向引擎变量的"恶意地址"写入
 *   - 无掩码版: 引擎变量被改写 (逃逸成功)
 *   - 掩码版:   引擎变量完好, 写入被钳进沙箱
 * 演示 2 (开销): 带访存的循环, 掩码 on/off 对比
 *
 * gcc -O2 -D_POSIX_C_SOURCE=199309L -o minisfi minisfi.c
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>

#define SB_SIZE (64UL << 20)
#define SB_MASK (SB_SIZE - 1)
#define SB_BASE 0x4000000000UL          /* 64MB 对齐 */

static uint8_t *sandbox;
volatile uint64_t g_marker = 0x1122334455667788;   /* 引擎私有数据(沙箱外) */

/* ================= guest 程序与 IR ================= */
enum { G_MOV_RI, G_MOV_RI64, G_ADD_RM, G_MOV_MR, G_ADD_RI, G_JNE, G_RET };
typedef struct { uint8_t id, len, reg, src; uint64_t imm; int32_t rel; } Dec;
enum { I_IMM, I_IMM64, I_ADD, I_LD64, I_ST64, I_SETNE0, I_BRC, I_EXIT };
enum { V_RAX=0, V_RCX=1, V_RBX=3 };     /* guest vreg 号 */
#define NOREG 0xFF
typedef struct { uint8_t op, dst, s1, s2; int64_t imm; int32_t tgt; } IROp;
static IROp ir[32]; static int ir_n;
static int cc_kind; static uint8_t cc_v;
static int pc2op_map[32];

static int dec1(const uint8_t *p, Dec *d) {
    memset(d, 0, sizeof *d);
    uint8_t rex = 0; int n = 0;
    if ((p[n] & 0xF0) == 0x40) rex = p[n++];
    uint8_t op = p[n++];
    if (op == 0x75) { d->id=G_JNE; d->rel=(int8_t)p[n++]; d->len=n; return 0; }
    if (op == 0xc3) { d->id=G_RET; d->len=n; return 0; }
    if ((op & 0xF8) == 0xB8) {                       /* movabs r64, imm64 */
        d->id=G_MOV_RI64; d->reg=(op&7)|((rex&1)?8:0);
        memcpy(&d->imm, p+n, 8); d->len=n+8; return 0;
    }
    uint8_t m = p[n++], mod = m>>6, reg = ((m>>3)&7)|((rex&4)?8:0), rm = m&7;
    if (op == 0xc7 && reg == 0 && mod == 3) {        /* mov r64, imm32 */
        d->id=G_MOV_RI; d->reg=rm;
        d->imm=(uint32_t)(p[n]|p[n+1]<<8|p[n+2]<<16|(uint32_t)p[n+3]<<24); d->len=n+4; return 0;
    }
    if (op == 0x83 && reg == 0 && mod == 3) {        /* add r64, imm8 */
        d->id=G_ADD_RI; d->reg=rm; d->imm=(int8_t)p[n]; d->len=n+1; return 0;
    }
    if (op == 0x03 && mod == 0) {                    /* add r64, [r64] */
        d->id=G_ADD_RM; d->reg=reg; d->src=rm; d->len=n; return 0;
    }
    if (op == 0x89 && mod == 0) {                    /* mov [r64], r64 */
        d->id=G_MOV_MR; d->src=reg; d->reg=rm; d->len=n; return 0;
    }
    return -1;
}
static void emit_ir(uint8_t op, uint8_t d, uint8_t s1, uint8_t s2, int64_t imm) {
    ir[ir_n++] = (IROp){op, d, s1, s2, imm, 0};
}
static int lift1(const Dec *d, int pc_next) {
    uint8_t t = 16;
    switch (d->id) {
    case G_MOV_RI:  emit_ir(I_IMM, d->reg, NOREG, NOREG, d->imm); cc_kind=0; break;
    case G_MOV_RI64:emit_ir(I_IMM64, d->reg, NOREG, NOREG, d->imm); cc_kind=0; break;
    case G_ADD_RM:  emit_ir(I_LD64, t, d->src, NOREG, 0);   /* t = [rbx]  */
                    emit_ir(I_ADD, d->reg, d->reg, t, 0);    /* dst += t   */
                    cc_kind=1; cc_v=d->reg; break;
    case G_MOV_MR:  emit_ir(I_ST64, d->src, d->reg, NOREG, 0); break;
    case G_ADD_RI:  emit_ir(I_ADD, d->reg, d->reg, NOREG, d->imm);
                    cc_kind=1; cc_v=d->reg; break;
    case G_JNE:     t=17;
                    if (cc_kind) emit_ir(I_SETNE0, t, cc_v, NOREG, 0);
                    emit_ir(I_BRC, t, NOREG, NOREG, 0);
                    ir[ir_n-1].tgt = pc2op_map[pc_next + d->rel];
                    return 1;
    case G_RET:     emit_ir(I_EXIT, NOREG, NOREG, NOREG, 0); return 1;
    }
    return 0;
}

/* ================= 发射器 (x86-64 host) ================= */
static uint8_t code[1024]; static int cn;
static int op_off[32], fix_off[8], fix_tgt[8], nfix;
/* host vreg 映射: v0=rax v1=rcx v3(guest rbx)=rdx, t16=r10, t17=r11 */
static int hreg(uint8_t v) {
    if (v==V_RAX) return 0; if (v==V_RCX) return 1;
    if (v==V_RBX) return 2; if (v==16) return 10; if (v==17) return 11;
    return -1;
}
static void B(uint8_t b){code[cn++]=b;}
static void I32(int32_t x){memcpy(code+cn,&x,4);cn+=4;}
static void I64(uint64_t x){memcpy(code+cn,&x,8);cn+=8;}
static uint8_t rexw(int r,int x,int b){return 0x40|0x08|((r&8)>>1)|((x&8)>>2)|(b&8);}

static uint64_t vframe[24];
static int sfi_on;                       /* 掩码开关 */

static void ld_st_emit(IROp *o, int is_st) {
    int ha = hreg(o->s1);                        /* 地址 guest 寄存器 (LD/ST 都在 s1) */
    int idx;
    if (sfi_on) {                                 /* SFI: mov r11, r<ha>; and r11, MASK */
        B(0x49 | ((ha&8)>>1)); B(0x89); B(0xC0 | ((ha&7)<<3) | 3);
        B(0x49); B(0x81); B(0xE3); I32((int32_t)SB_MASK);
        idx = 11;
    } else idx = ha;
    if (is_st) {                                  /* mov [r14+idx], r<hv> */
        int hv = hreg(o->dst);                    /* 值在 dst */
        B(0x40|0x08|((hv&8)>>1)|((idx&8)>>2)|0x01); B(0x89);
        B(0x04 | ((hv&7)<<3)); B(((idx&7)<<3) | 6);
    } else {                                      /* mov r<hdst>, [r14+idx] */
        int hdst = hreg(o->dst);
        B(0x40|0x08|((hdst&8)>>1)|((idx&8)>>2)|0x01); B(0x8B);
        B(0x04 | ((hdst&7)<<3)); B(((idx&7)<<3) | 6);
    }
}

static void emit_all(void) {
    /* prologue: push r14/r15; r15=frame; r14=sandbox_base; 装载 v0,v1,v3 */
    B(0x41);B(0x54); B(0x41);B(0x55);
    B(0x49);B(0xBF);I64((uintptr_t)vframe);
    B(0x49);B(0xBE);I64((uintptr_t)sandbox);
    B(0x49);B(0x8B);B(0x44);B(0x27);B(0x00);   /* rax = [r15]    */
    B(0x49);B(0x8B);B(0x4C);B(0x27);B(0x08);   /* rcx = [r15+8]  */
    B(0x49);B(0x8B);B(0x54);B(0x27);B(0x18);   /* rdx = [r15+0x18](v3) */

    for (int i = 0; i < ir_n; i++) {
        op_off[i] = cn;
        IROp *o = &ir[i];
        if (o->op == I_IMM)      { B(0x48);B(0xC7);B(0xC0+hreg(o->dst));I32((int32_t)o->imm); }
        else if (o->op == I_IMM64){ B(0x48);B(0xB8+hreg(o->dst));I64(o->imm); }
        else if (o->op == I_ADD) {
            int h = hreg(o->dst);
            if (o->s2 != NOREG) { B(rexw(hreg(o->s2),0,h));B(0x01);B(0xC0|hreg(o->s2)<<3|h); }
            else if ((int8_t)o->imm == o->imm) { B(0x48|(h&8));B(0x83);B(0xC0|(h&7));B(o->imm); }
            else { B(0x48|(h&8));B(0x81);B(0xC0|(h&7));I32((int32_t)o->imm); }
        }
        else if (o->op == I_LD64) ld_st_emit(o, 0);
        else if (o->op == I_ST64) ld_st_emit(o, 1);
        else if (o->op == I_SETNE0 && i+1 < ir_n && ir[i+1].op == I_BRC
                 && ir[i+1].dst == o->dst && hreg(o->s1) >= 0) {
            int h = hreg(o->s1);
            B(0x48);B(0x83);B(0xF8+h);B(0x00);           /* cmp r,0 */
            B(0x0F);B(0x85); fix_off[nfix]=cn; fix_tgt[nfix]=ir[i+1].tgt; nfix++; I32(0);
            op_off[i+1] = cn; i++;
        }
        else if (o->op == I_EXIT) {
            B(0x49);B(0x89);B(0x44);B(0x27);B(0x00);     /* [r15]=rax   */
            B(0x49);B(0x89);B(0x4C);B(0x27);B(0x08);     /* [r15+8]=rcx */
            B(0x49);B(0x89);B(0x54);B(0x27);B(0x18);     /* [r15+0x18]=rdx */
            B(0x41);B(0x5D);B(0x41);B(0x5C);B(0xC3);
        }
        else { printf("??op%d\n", o->op); exit(1); }
    }
    for (int f = 0; f < nfix; f++)
        *(int32_t*)(code+fix_off[f]) = op_off[fix_tgt[f]] - (fix_off[f]+4);
}

static void run(const uint8_t *prog, int plen, const char *tag) {
    ir_n = 0; nfix = 0; cn = 0; cc_kind = 0;
    int pc = 0;
    while (pc < plen) {
        Dec d;
        if (dec1(prog+pc, &d) < 0) { printf("%s: ?? at %x\n", tag, pc); exit(1); }
        pc2op_map[pc] = ir_n;
        lift1(&d, pc + d.len);
        pc += d.len;
    }
    emit_all();
    if (getenv("DUMP")) { fprintf(stderr, "[%s] %d bytes:", tag, cn); for (int i=0;i<cn;i++) fprintf(stderr, " %02x", code[i]); fprintf(stderr, "\n"); }
    void *page = mmap(NULL, 4096, PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    memcpy(page, code, cn);
    ((void(*)(void))page)();
    munmap(page, 4096);
}

static double now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec*1e3 + ts.tv_nsec/1e6;
}

int main(void) {
    sandbox = mmap((void*)SB_BASE, SB_SIZE, PROT_READ|PROT_WRITE,
                   MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE, -1, 0);
    if (sandbox != (void*)SB_BASE) { perror("sandbox mmap"); return 1; }
    memset((void*)sandbox, 0, SB_SIZE);
    *(uint64_t*)sandbox = 7;                       /* 沙箱首 qword = 7 (timing 循环读它) */

    /* ---- 演示 1: 恶意 guest 试图改写引擎变量 g_marker ---- */
    uint64_t off = (uintptr_t)&g_marker - SB_BASE; /* guest 算出的"引擎地址偏移" */
    uint8_t attack[] = {
        0x48,0xBB, 0,0,0,0,0,0,0,0,               /* movabs rbx, <off> — 占位, 运行前填 */
        0x48,0x89,0x03,                            /* mov [rbx], rax    */
        0xC3,
    };
    memcpy(attack+2, &off, 8);
    vframe[V_RAX] = 0xDEADBEEF;

    sfi_on = 0;                                    /* 无掩码: 逃逸 */
    run(attack, sizeof attack, "raw");
    printf("[无 SFI]   g_marker = %#lx  %s\n", (unsigned long)g_marker,
           g_marker==0xDEADBEEF ? "← 被恶意改写, 逃逸成功!" : "(未变)");

    g_marker = 0x1122334455667788;                 /* 恢复 */
    uint64_t clamp = off & SB_MASK;                /* 掩码后实际落点 */
    sfi_on = 1;                                    /* 掩码: 钳进沙箱 */
    run(attack, sizeof attack, "sfi");
    printf("[SFI 掩码] g_marker = %#lx  %s\n", (unsigned long)g_marker,
           g_marker==0x1122334455667788 ? "← 引擎完好" : "← 被改?!");
    printf("           恶意写入被钳到沙箱内 sandbox[%#lx] = %#lx\n",
           (unsigned long)clamp, *(unsigned long*)(sandbox+clamp));

    /* ---- 演示 2: 掩码开销 ---- */
    uint8_t loop[] = {
        0x48,0xC7,0xC1,0x00,0xE1,0xF5,0x05,        /* mov rcx, 100000000 */
        0x48,0xC7,0xC3,0x00,0x00,0x00,0x00,        /* mov rbx, 0         */
        /* L: */ 0x48,0x03,0x03,                   /*   add rax,[rbx]    */
        0x48,0x83,0xC1,0xFF,                       /*   add rcx,-1       */
        0x75,0xF7,                                 /*   jne L            */
        0xC3,
    };
    for (int mode = 0; mode <= 1; mode++) {
        sfi_on = mode;
        vframe[V_RAX]=0; vframe[V_RCX]=0; vframe[V_RBX]=0;
        double t0 = now_ms();
        run(loop, sizeof loop, "t");
        double t1 = now_ms();
        printf("[%s] 访存循环 1 亿迭代: %.1f ms (rax=%lu)\n",
               mode ? "SFI 掩码" : "无掩码 ", t1-t0, (unsigned long)vframe[V_RAX]);
    }
    return 0;
}
