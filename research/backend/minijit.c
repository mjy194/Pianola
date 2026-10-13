/* minijit.c — 第一个真后端: IR op -> x86-64 机器码 -> 可执行页运行
 * 复用 minispin 的 guest 程序与 IR; 对比: 解释器 620ms vs JIT vs native 57ms
 * 编译: gcc -O2 -D_POSIX_C_SOURCE=199309L -o minijit minijit.c
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <sys/mman.h>

/* ---- guest 程序与 IR: 与 minispin 完全一致 ---- */
static const uint8_t guest[] = {
    0x48,0xc7,0xc1,0x00,0xe1,0xf5,0x05,   /* mov rcx, 100000000 */
    0x48,0x83,0xc0,0x03,                  /* add rax, 3         */
    0x48,0x83,0xc1,0xff,                  /* add rcx, -1        */
    0x75,0xf6,                            /* jne 0x07           */
    0xc3,
};
enum { G_MOV_RI, G_ADD_RI, G_JNE, G_RET };
typedef struct { uint8_t id, len, reg; uint64_t imm; int32_t rel; } Dec;
enum { I_IMM, I_ADD, I_SETNE0, I_BRC, I_EXIT };
enum { R_RAX=0, R_RCX=1 };
#define NOREG 0xFF
typedef struct { uint8_t op, dst, s1, s2; int64_t imm; int32_t tgt; } IROp;
static IROp ir[16]; static int ir_n;
static int cc_kind; static uint8_t cc_v;
static int pc2op_map[16];

static int dec1(const uint8_t *p, Dec *d) {
    memset(d, 0, sizeof *d);
    uint8_t rex = 0; int n = 0;
    if ((p[n] & 0xF0) == 0x40) rex = p[n++];
    uint8_t op = p[n++];
    if (op == 0x75) { d->id=G_JNE; d->rel=(int8_t)p[n++]; d->len=n; return 0; }
    if (op == 0xc3) { d->id=G_RET; d->len=n; return 0; }
    uint8_t m = p[n++], reg = (m>>3)&7, rm = m&7;
    if (op == 0xc7) { d->id=G_MOV_RI; d->reg=rm;
        d->imm=(uint32_t)(p[n]|p[n+1]<<8|p[n+2]<<16|(uint32_t)p[n+3]<<24); d->len=n+4; return 0; }
    if (op == 0x83 && reg == 0) { d->id=G_ADD_RI; d->reg=rm; d->imm=(int8_t)p[n]; d->len=n+1; return 0; }
    return -1;
}
static void emit_ir(uint8_t op, uint8_t d, uint8_t s1, uint8_t s2, int64_t imm) {
    ir[ir_n++] = (IROp){op, d, s1, s2, imm, 0};
}
static int pc2op(int pc) { return pc2op_map[pc]; }
static int lift1(const Dec *d, int pc_next) {
    uint8_t t;
    switch (d->id) {
    case G_MOV_RI: emit_ir(I_IMM, d->reg, NOREG, NOREG, d->imm); cc_kind=0; break;
    case G_ADD_RI: emit_ir(I_ADD, d->reg, d->reg, NOREG, d->imm);
                   cc_kind=1; cc_v=d->reg; break;
    case G_JNE:    t=17;
                   if (cc_kind) emit_ir(I_SETNE0, t, cc_v, NOREG, 0);
                   emit_ir(I_BRC, t, NOREG, NOREG, 0);
                   ir[ir_n-1].tgt = pc2op(pc_next + d->rel);
                   return 1;
    case G_RET:    emit_ir(I_EXIT, NOREG, NOREG, NOREG, 0); return 1;
    }
    return 0;
}

/* ---- guest 状态帧: vreg 在块间以此为准 ---- */
static uint64_t v[24];
/* host 寄存器映射 (仅 caller-saved, 块入口装载/出口写回): v0->rax v1->rcx */
static const int8_t HREG[16] = {0, 1, -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};

/* ---- 发射器 ---- */
static uint8_t code[4096]; static int cn;
static int  op_off[16];                       /* op 下标 -> 代码偏移 */
static int  fixup_off[8], fixup_tgt[8], nfix; /* jne rel32 回填 */

static void B(uint8_t b) { code[cn++] = b; }
static void I32(int32_t x) { memcpy(code+cn, &x, 4); cn += 4; }

int main(void) {
    /* decode + lift (同 minispin) */
    int pc = 0;
    while (pc < (int)sizeof guest) {
        Dec d;
        if (dec1(guest+pc, &d) < 0) { printf("??\n"); return 1; }
        pc2op_map[pc] = ir_n;
        lift1(&d, pc + d.len);
        pc += d.len;
    }
    printf("IR ops: %d\n", ir_n);

    /* ---- 发射 ---- */
    /* prologue: push r15; mov r15, imm64(frame); mov rax,[r15+0]; mov rcx,[r15+8] */
    B(0x41); B(0x55);
    B(0x49); B(0xBF); memcpy(code+cn, &(uint64_t){(uintptr_t)v}, 8); cn += 8;
    B(0x49); B(0x8B); B(0x44); B(0x27); B(0x00);          /* mov rax,[r15+0]  */
    B(0x49); B(0x8B); B(0x4C); B(0x27); B(0x08);          /* mov rcx,[r15+8]  */

    for (int i = 0; i < ir_n; i++) {
        op_off[i] = cn;
        IROp *o = &ir[i];
        if (o->op == I_IMM && HREG[o->dst] >= 0) {         /* mov r64, imm32 */
            B(0x48); B(0xC7); B(0xC0 + HREG[o->dst]); I32((int32_t)o->imm);
        } else if (o->op == I_ADD && HREG[o->dst] >= 0 && HREG[o->s1] >= 0) {
            if (o->s2 != NOREG && HREG[o->s2] >= 0) {      /* add r64, r64 */
                B(0x48); B(0x01); B(0xC0 + HREG[o->dst] + 8*HREG[o->s2]);
            } else {                                      /* add r64, imm8/imm32 */
                int64_t imm = o->imm;
                if (imm == (int8_t)imm) { B(0x48); B(0x83); B(0xC0 + HREG[o->dst]); B((int8_t)imm); }
                else                    { B(0x48); B(0x81); B(0xC0 + HREG[o->dst]); I32((int32_t)imm); }
            }
        } else if (o->op == I_SETNE0 && i+1 < ir_n && ir[i+1].op == I_BRC
                   && ir[i+1].dst == o->dst && HREG[o->s1] >= 0) {
            /* 融合: SETNE0+BRC -> cmp r64,0; jne rel32  (微窥孔) */
            int h = HREG[o->s1];
            B(0x48); B(0x83); B(0xF8 + h); B(0x00);        /* cmp r64, 0 */
            B(0x0F); B(0x85);                              /* jne rel32  */
            fixup_off[nfix] = cn; fixup_tgt[nfix] = ir[i+1].tgt; nfix++;
            I32(0);
            op_off[i+1] = cn; i++;                         /* 跳过 BRC */
        } else if (o->op == I_EXIT) {
            /* epilogue: 写回; pop r15; ret */
            B(0x49); B(0x89); B(0x44); B(0x27); B(0x00);  /* mov [r15+0],rax */
            B(0x49); B(0x89); B(0x4C); B(0x27); B(0x08);  /* mov [r15+8],rcx */
            B(0x41); B(0x5D); B(0xC3);
        } else { printf("emitter: 不支持的 op/操作数组合 (op=%d)\n", o->op); return 1; }
    }
    for (int f = 0; f < nfix; f++)                          /* 回填 rel32 */
        *(int32_t*)(code + fixup_off[f]) = op_off[fixup_tgt[f]] - (fixup_off[f] + 4);

    printf("生成 %d 字节:\n", cn);
    for (int i = 0; i < cn; i++) printf("%02x ", code[i]);
    printf("\n");

    /* ---- 拷进可执行页并运行 ---- */
    void *page = mmap(NULL, 4096, PROT_READ|PROT_WRITE|PROT_EXEC,
                      MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    memcpy(page, code, cn);

    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    double t0 = ts.tv_sec*1e9 + ts.tv_nsec;
    ((void(*)(void))page)();
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double t1 = ts.tv_sec*1e9 + ts.tv_nsec;

    printf("JIT 执行: %.3f s -> %.2f ns/guest-insn (rcx=%lu rax=%lu, 期望 0/300000000)\n",
           (t1-t0)/1e9, (t1-t0)/3.0e8, (unsigned long)v[R_RCX], (unsigned long)v[R_RAX]);
    munmap(page, 4096);
    return 0;
}
