/* minilift.c — 最小可运行 DBT 前端演示: decode -> lift -> IR -> 解释执行
 * 编译: gcc -O2 -o minilift minilift.c && ./minilift
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* ============ guest 程序 (x86-64) ============
 * 00: 48 c7 c0 03 00 00 00   mov rax, 3
 * 07: 48 8b 4c 04 10         mov rcx, [rsp+rax*1+0x10]
 * 0c: 48 01 c8               add rax, rcx
 * 0f: 48 ff c9               dec rcx
 * 12: 75 f3                  jne 0x07
 * 14: c3                     ret
 */
static const uint8_t guest[] = {
    0x48,0xc7,0xc0,0x03,0x00,0x00,0x00,
    0x48,0x8b,0x4c,0x04,0x10,
    0x48,0x01,0xc8,
    0x48,0xff,0xc9,
    0x75,0xf3,
    0xc3,
};

/* ============ 1. decoder 输出: 与 iced Instruction 同角色的契约结构 ============ */
enum { G_MOV_RI, G_MOV_RM, G_ADD_RR, G_DEC_R, G_JNE, G_RET };
typedef struct {
    uint8_t id, len;
    uint8_t reg, src;              /* 寄存器操作数 (vreg 号) */
    uint8_t base, idx, scale;      /* 内存操作数 */
    int32_t disp; uint64_t imm; int32_t rel;
} Dec;

/* 只认本例的编码, 但 modrm/SIB 解析是真的 */
static int dec1(const uint8_t *p, Dec *d) {
    memset(d, 0, sizeof *d);
    uint8_t rex = 0; int n = 0;
    if ((p[n] & 0xF0) == 0x40) rex = p[n++];
    uint8_t op = p[n++];
    if (op == 0x75) { d->id=G_JNE; d->rel=(int8_t)p[n++]; d->len=n; return 0; }
    if (op == 0xc3) { d->id=G_RET; d->len=n; return 0; }
    uint8_t m = p[n++];
    uint8_t mod = m>>6, reg = ((m>>3)&7) | ((rex&4)?8:0), rm = m&7;
    switch (op) {
    case 0xc7: /* mov r/m64, imm32 (/0) */
        d->id = G_MOV_RI; d->reg = rm;
        d->imm = (int32_t)(p[n] | p[n+1]<<8 | p[n+2]<<16 | (uint32_t)p[n+3]<<24);
        d->len = n+4; return 0;
    case 0x8b: { /* mov r64, r/m64 */
        d->id = G_MOV_RM; d->reg = reg;
        uint8_t s = p[n++];                 /* rm==4: SIB */
        d->scale = 1 << (s>>6);
        d->idx  = ((s>>3)&7) | ((rex&2)?8:0);
        d->base = (s&7)      | ((rex&1)?8:0);
        if (mod == 1) d->disp = (int8_t)p[n++];
        d->len = n; return 0; }
    case 0x01: /* add r/m64, r64 (mod==3) */
        d->id = G_ADD_RR; d->reg = rm; d->src = reg; d->len = n; return 0;
    case 0xff: /* group5, /1 = dec r/m64 */
        d->id = G_DEC_R; d->reg = rm; d->len = n; return 0;
    }
    return -1;
}

/* ============ 2. IR: 一个 POD 结构体数组, 这就是全部 ============ */
enum { I_IMM, I_ADD, I_SUB, I_LD64, I_SETNE0, I_BRC, I_EXIT };
enum { R_RAX=0, R_RCX=1, R_RSP=4 };          /* vreg 0..15 = guest 寄存器 */
#define NOREG 0xFF                            /* 无操作数哨兵 */
typedef struct {
    uint8_t  op;
    uint8_t  dst, s1, s2;                     /* vreg 号 */
    int64_t  imm;                             /* s2==NOREG 时用作立即数 */
    int32_t  tgt;                             /* 分支目标 = op 数组下标 */
} IROp;

static IROp ir[64];
static int   ir_n;

/* lazy flags: 只登记, 消费(jcc)时才物化 — QEMU cc_op/cc_dst 的微缩版 */
static int     cc_kind;                       /* 0=无效, 1=结果在 cc_v */
static uint8_t cc_v;

static void emit(uint8_t op, uint8_t d, uint8_t s1, uint8_t s2, int64_t imm) {
    IROp *o = &ir[ir_n++];
    o->op=op; o->dst=d; o->s1=s1; o->s2=s2; o->imm=imm; o->tgt=0;
}

static uint8_t ntemp = 16;                    /* 16.. 为临时变量 */

/* ============ 3. lifter: Dec -> 若干 IROp ============ */
static int lift1(const Dec *d, int pc_next, int tgt_pc2op(int)) {
    uint8_t t;
    switch (d->id) {
    case G_MOV_RI:
        emit(I_IMM, d->reg, NOREG, NOREG, d->imm);
        cc_kind = 0;
        break;
    case G_MOV_RM: /* mov rcx,[rsp+rax*1+0x10] -> 3 个 op */
        t = ntemp++;
        emit(I_ADD, t, d->base, d->idx, 0);             /* t = base + index  */
        if (d->disp) emit(I_ADD, t, t, NOREG, d->disp); /* t += disp         */
        emit(I_LD64, d->reg, t, NOREG, 0);              /* reg = [t]         */
        cc_kind = 0;
        break;
    case G_ADD_RR:
        emit(I_ADD, d->reg, d->reg, d->src, 0);
        cc_kind = 1; cc_v = d->reg;           /* 登记: 结果在 v[reg] */
        break;
    case G_DEC_R:
        emit(I_SUB, d->reg, d->reg, NOREG, 1);
        cc_kind = 1; cc_v = d->reg;
        break;
    case G_JNE: /* 物化 !ZF 再条件分支 — 2 个 op */
        t = ntemp++;
        if (cc_kind) emit(I_SETNE0, t, cc_v, NOREG, 0); /* t = (v!=0) = !ZF  */
        emit(I_BRC, t, NOREG, NOREG, 0);
        ir[ir_n-1].tgt = tgt_pc2op(pc_next + d->rel);
        return 1;                             /* block 结束 */
    case G_RET:
        emit(I_EXIT, NOREG, NOREG, NOREG, 0);
        return 1;
    }
    return 0;
}

/* ============ 4. 后端: 解释执行 IR (真实系统这里是发射 host 机器码) ============ */
static void exec(const IROp *code, uint64_t *v, uint8_t *mem) {
    int pc = 0;
    for (;;) {
        const IROp *o = &code[pc];
        switch (o->op) {
        case I_IMM:  v[o->dst] = o->imm; pc++; break;
        case I_ADD:  v[o->dst] = v[o->s1] + (o->s2!=NOREG ? v[o->s2] : (uint64_t)o->imm); pc++; break;
        case I_SUB:  v[o->dst] = v[o->s1] - (o->s2!=NOREG ? v[o->s2] : (uint64_t)o->imm); pc++; break;
        case I_LD64: memcpy(&v[o->dst], &mem[v[o->s1]], 8); pc++; break;
        case I_SETNE0: v[o->dst] = (v[o->s1] != 0); pc++; break;
        case I_BRC:  if (v[o->dst]) pc = o->tgt; else pc++; break;
        case I_EXIT: return;
        }
    }
}

/* ============ 演示 ============ */
static int pc2op_map[32];                    /* guest pc -> ir 下标, 用于分支目标 */
static int pc2op(int pc) { return pc2op_map[pc]; }

static const char *vn(uint8_t r) {
    static const char *g[] = {"rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi"};
    static char b[4][8]; static int w;
    char *p = b[w++ & 3];                    /* 轮转缓冲: 一条 printf 里可多次调用 */
    if (r < 16) snprintf(p,8,"%s",g[r]);
    else        snprintf(p,8,"t%d",r-16);
    return p;
}

static void drop(const IROp *o) {
    switch (o->op) {
    case I_IMM:    printf("IMM    %s = %#lx\n", vn(o->dst), (unsigned long)o->imm); break;
    case I_ADD:
        if (o->s2 != NOREG) printf("ADD    %s = %s + %s\n", vn(o->dst), vn(o->s1), vn(o->s2));
        else                printf("ADD    %s = %s + %#lx\n", vn(o->dst), vn(o->s1), (unsigned long)o->imm);
        break;
    case I_SUB:    printf("SUB    %s = %s - %#lx\n", vn(o->dst), vn(o->s1), (unsigned long)o->imm); break;
    case I_LD64:   printf("LD64   %s = [%s]\n", vn(o->dst), vn(o->s1)); break;
    case I_SETNE0: printf("SETNE0 %s = (%s != 0)\n", vn(o->dst), vn(o->s1)); break;
    case I_BRC:    printf("BRC    if %s -> [%d]\n", vn(o->dst), o->tgt); break;
    case I_EXIT:   printf("EXIT\n"); break;
    }
}

int main(void) {
    uint64_t v[24] = {0};
    static uint8_t mem[4096];
    v[R_RSP] = 0x100;
    mem[0x113] = 8; mem[0x11b] = 1;          /* 两轮加载窗口不重叠 */

    int pc = 0, blk = 0;
    printf("========== lift: guest 指令 -> IR ops ==========\n");
    while (pc < (int)sizeof guest) {
        Dec d;
        if (dec1(guest+pc, &d) < 0) { printf("?? at %x\n", pc); return 1; }
        pc2op_map[pc] = ir_n;                 /* 本条指令的 IR 起点 */
        if (d.id==G_JNE || d.id==G_RET) { blk++; printf("\n-- block %d --\n", blk); }
        int start = ir_n;
        lift1(&d, pc + d.len, pc2op);
        printf("%04x: ", pc);
        for (int i = 0; i < d.len; i++) printf("%02x ", guest[pc+i]);
        printf("\n");
        for (int i = start; i < ir_n; i++) {
            printf("        [%2d] ", i);
            drop(&ir[i]);
        }
        pc += d.len;
    }

    printf("\n========== 执行 IR (解释器代替真实后端) ==========\n");
    exec(ir, v, mem);
    printf("final: rax=%lu rcx=%lu  (期望 rax=12 rcx=0)\n",
           (unsigned long)v[R_RAX], (unsigned long)v[R_RCX]);
    return 0;
}
