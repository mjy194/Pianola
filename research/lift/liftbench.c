/* liftbench.c — 量化 lift1 机制成本: Dec -> IROp, 无 decode 无执行
 * gcc -O2 -D_POSIX_C_SOURCE=199309L -o liftbench liftbench.c
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

enum { G_MOV_RI, G_MOV_RM, G_ADD_RR, G_DEC_R, G_JNE, G_RET };
typedef struct {
    uint8_t id, len;
    uint8_t reg, src;
    uint8_t base, idx, scale;
    int32_t disp; uint64_t imm; int32_t rel;
} Dec;

enum { I_IMM, I_ADD, I_SUB, I_LD64, I_SETNE0, I_BRC, I_EXIT };
#define NOREG 0xFF
typedef struct {
    uint8_t op; uint8_t dst, s1, s2; int64_t imm; int32_t tgt;
} IROp;

static IROp ir[512];
static int ir_n;
static int cc_kind; static uint8_t cc_v;
static uint8_t ntemp = 16;

static void emit(uint8_t op, uint8_t d, uint8_t s1, uint8_t s2, int64_t imm) {
    IROp *o = &ir[ir_n];
    o->op=op; o->dst=d; o->s1=s1; o->s2=s2; o->imm=imm; o->tgt=0;
    ir_n++;
}

static int lift1(const Dec *d, int pc_next, int tgt_pc2op(int)) {
    uint8_t t;
    switch (d->id) {
    case G_MOV_RI:
        emit(I_IMM, d->reg, NOREG, NOREG, d->imm); cc_kind = 0; break;
    case G_MOV_RM:
        t = ntemp++;
        emit(I_ADD, t, d->base, d->idx, 0);
        if (d->disp) emit(I_ADD, t, t, NOREG, d->disp);
        emit(I_LD64, d->reg, t, NOREG, 0);
        cc_kind = 0; break;
    case G_ADD_RR:
        emit(I_ADD, d->reg, d->reg, d->src, 0);
        cc_kind = 1; cc_v = d->reg; break;
    case G_DEC_R:
        emit(I_SUB, d->reg, d->reg, NOREG, 1);
        cc_kind = 1; cc_v = d->reg; break;
    case G_JNE:
        t = ntemp++;
        if (cc_kind) emit(I_SETNE0, t, cc_v, NOREG, 0);
        emit(I_BRC, t, NOREG, NOREG, 0);
        ir[ir_n-1].tgt = tgt_pc2op(pc_next + d->rel);
        return 1;
    case G_RET:
        emit(I_EXIT, NOREG, NOREG, NOREG, 0);
        return 1;
    }
    return 0;
}

static double now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + ts.tv_nsec;
}
static int stub(int pc) { return 0; }

int main(void) {
    /* 混合比例接近真实整数代码: mov 多, alu 次之, 分支少 */
    static const Dec forms[] = {
        {G_MOV_RI, 7, .reg=0,                    .imm=0x1234},
        {G_MOV_RM, 5, .reg=1, .base=4, .idx=0, .scale=1, .disp=0x10},
        {G_ADD_RR, 3, .reg=0, .src=1},
        {G_DEC_R,  3, .reg=1},
        {G_JNE,    2, .rel=-13},
        {G_MOV_RI, 7, .reg=2,                    .imm=0x5678},
        {G_MOV_RM, 5, .reg=3, .base=5, .idx=6, .scale=1, .disp=0x20},
        {G_ADD_RR, 3, .reg=2, .src=3},
    };
    const int NF = sizeof forms / sizeof forms[0];
    const long ROUNDS = 4000000;             /* 4M × 8 = 32M 条 */

    double best = 1e18; long total_ops = 0;
    for (int rep = 0; rep < 5; rep++) {
        long ops = 0;
        double t0 = now_ns();
        for (long r = 0; r < ROUNDS; r++) {
            ir_n = 0; ntemp = 16;              /* 新 block */
            for (int i = 0; i < NF; i++) {
                lift1(&forms[i], 0, stub);
                ops++;
            }
        }
        double t1 = now_ns();
        double ns_per = (t1 - t0) / ((double)ROUNDS * NF);
        if (ns_per < best) best = ns_per;
        total_ops = ops;
    }
    printf("lift: %.2f ns/insn  (%ld insns lifted)\n", best, total_ops);
    return 0;
}
