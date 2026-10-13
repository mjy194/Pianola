/* minispin.c — IR 解释器级性能对比: 同一个 1 亿次循环
 * native vs minispin(IR 解释器) vs qemu(TCG JIT)
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

/* guest: mov rcx,100M ; L: add rax,3 ; add rcx,-1 ; jne L ; ret */
static const uint8_t guest[] = {
    0x48,0xc7,0xc1,0x00,0xe1,0xf5,0x05,   /* mov rcx, 100000000 */
    0x48,0x83,0xc0,0x03,                  /* add rax, 3         */
    0x48,0x83,0xc1,0xff,                  /* add rcx, -1        */
    0x75,0xf6,                            /* jne 0x07           */
    0xc3,                                 /* ret                */
};

enum { G_MOV_RI, G_ADD_RI, G_JNE, G_RET };
typedef struct { uint8_t id, len, reg; uint64_t imm; int32_t rel; } Dec;

static int dec1(const uint8_t *p, Dec *d) {
    memset(d, 0, sizeof *d);
    uint8_t rex = 0; int n = 0;
    if ((p[n] & 0xF0) == 0x40) rex = p[n++];
    uint8_t op = p[n++];
    if (op == 0x75) { d->id=G_JNE; d->rel=(int8_t)p[n++]; d->len=n; return 0; }
    if (op == 0xc3) { d->id=G_RET; d->len=n; return 0; }
    uint8_t m = p[n++], reg = (m>>3)&7, rm = m&7;
    if (op == 0xc7) {                        /* mov r64, imm32 */
        d->id=G_MOV_RI; d->reg=rm;
        d->imm=(uint32_t)(p[n]|p[n+1]<<8|p[n+2]<<16|(uint32_t)p[n+3]<<24);
        d->len=n+4; return 0;
    }
    if (op == 0x83 && reg == 0) {            /* add r64, imm8 */
        d->id=G_ADD_RI; d->reg=rm; d->imm=(int8_t)p[n]; d->len=n+1; return 0;
    }
    return -1;
}

enum { I_IMM, I_ADD, I_SETNE0, I_BRC, I_EXIT };
enum { R_RAX=0, R_RCX=1 };
#define NOREG 0xFF
typedef struct { uint8_t op, dst, s1, s2; int64_t imm; int32_t tgt; } IROp;
static IROp ir[16]; static int ir_n;
static int cc_kind; static uint8_t cc_v;

static void emit(uint8_t op, uint8_t d, uint8_t s1, uint8_t s2, int64_t imm) {
    ir[ir_n++] = (IROp){op, d, s1, s2, imm, 0};
}
static int lift1(const Dec *d, int pc_next, int pc2op(int)) {
    uint8_t t;
    switch (d->id) {
    case G_MOV_RI: emit(I_IMM, d->reg, NOREG, NOREG, d->imm); cc_kind=0; break;
    case G_ADD_RI: emit(I_ADD, d->reg, d->reg, NOREG, d->imm);
                   cc_kind=1; cc_v=d->reg; break;
    case G_JNE:    t=17;
                   if (cc_kind) emit(I_SETNE0, t, cc_v, NOREG, 0);
                   emit(I_BRC, t, NOREG, NOREG, 0);
                   ir[ir_n-1].tgt = pc2op(pc_next + d->rel);
                   return 1;
    case G_RET:    emit(I_EXIT, NOREG, NOREG, NOREG, 0); return 1;
    }
    return 0;
}

static double now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec*1e9 + ts.tv_nsec;
}
static int pc2op_map[16];
static int pc2op(int pc) { return pc2op_map[pc]; }

int main(void) {
    uint64_t v[18] = {0};
    int pc = 0;
    double t0 = now_ns();
    while (pc < (int)sizeof guest) {          /* decode + lift */
        Dec d;
        if (dec1(guest+pc, &d) < 0) { printf("?? %x\n", pc); return 1; }
        pc2op_map[pc] = ir_n;
        lift1(&d, pc + d.len, pc2op);
        pc += d.len;
    }
    double t1 = now_ns();
    printf("lift 一次性: %.0f ns, %d 个 IR op\n", t1-t0, ir_n);
    for (int i = 0; i < ir_n; i++) {
        IROp *o = &ir[i];
        printf("  [%d] op=%d dst=%d s1=%d s2=%d imm=%ld tgt=%d\n",
               i, o->op, o->dst, o->s1, o->s2, (long)o->imm, o->tgt);
    }

    /* 执行: 100M 次迭代 x (add,add,jne) = 3 亿 guest insn */
    t0 = now_ns();
    int xpc = 0;
    for (;;) {
        const IROp *o = &ir[xpc];
        switch (o->op) {
        case I_IMM:  v[o->dst]=o->imm; xpc++; break;
        case I_ADD:  v[o->dst]=v[o->s1]+(o->s2!=NOREG?v[o->s2]:(uint64_t)o->imm); xpc++; break;
        case I_SETNE0: v[o->dst]=(v[o->s1]!=0); xpc++; break;
        case I_BRC:  if (v[o->dst]) xpc=o->tgt; else xpc++; break;
        case I_EXIT: goto done;
        }
    }
done:
    t1 = now_ns();
    double ginsns = 3.0e8;
    printf("IR 解释器: %.3f s -> %.2f ns/guest-insn (rcx=%lu rax=%lu)\n",
           (t1-t0)/1e9, (t1-t0)/ginsns, (unsigned long)v[R_RCX], (unsigned long)v[R_RAX]);
    return 0;
}
