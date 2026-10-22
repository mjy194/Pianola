/* SSE lifter tests: decode -> lift -> assert IR sequences. */
#include <pno/dec.h>
#include <pno/ir.h>
#include <pno/lft.h>

#include <stdio.h>
#include <string.h>

static int failures;

static pno_ir_t buf[16];
static pno_irb_t irb;
static pno_dec_t dec;
static pno_ins_t ins;

/* Decode one instruction and lift it; returns decode rc, or -102 when the
 * lifter declines. */
static int lift(const uint8_t *bytes, size_t n) {
    memset(buf, 0, sizeof(buf));
    if (!pno_irb_init(&irb, buf, 16))
        return -100;
    if (!pno_dec_init(&dec, bytes, n, 0, PNO_DEC_MODE_64))
        return -101;
    int rc = pno_dec_decode(&dec, &ins);
    if (rc <= 0)
        return rc;
    return pno_lft_one(&ins, &irb) ? rc : -102;
}

static void expect(const char *name, int ok) {
    if (!ok) {
        fprintf(stderr, "[lft] FAIL: %s\n", name);
        failures++;
    }
}

static int op_is(const pno_ir_t *ir, pno_irop_t op) {
    return ir->op == op;
}

int main(void) {
    /* pxor xmm0, xmm0: dst is also a source -> read, read, vbin, write. */
    {
        static const uint8_t b[] = {0x66, 0x0f, 0xef, 0xc0};
        expect("pxor rc", lift(b, sizeof b) == 4);
        expect("pxor ir count", irb.nr == 4);
        expect("pxor read0", op_is(&buf[0], PNO_IR_VEC_READ) && buf[0].r0 == PNO_REG_XMM0);
        expect("pxor read1", op_is(&buf[1], PNO_IR_VEC_READ) && buf[1].r0 == PNO_REG_XMM0);
        expect("pxor vbin", op_is(&buf[2], PNO_IR_VBIN)
             && buf[2].sub == PNO_OP_PXOR && buf[2].lanes == 128);
        expect("pxor write", op_is(&buf[3], PNO_IR_VEC_WRITE) && buf[3].r0 == PNO_REG_XMM0);
    }

    /* movdqu xmm1, [rax] -> lea, vload, write. */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x6f, 0x08};
        expect("movdqu load rc", lift(b, sizeof b) == 4);
        expect("movdqu count", irb.nr == 3);
        expect("movdqu lea", op_is(&buf[0], PNO_IR_LEA) && buf[0].r0 == PNO_REG_RAX);
        expect("movdqu vload", op_is(&buf[1], PNO_IR_VLOAD) && buf[1].lanes == 128);
        expect("movdqu write xmm1", op_is(&buf[2], PNO_IR_VEC_WRITE) && buf[2].r0 == PNO_REG_XMM1);
    }

    /* movdqu [rax], xmm1 -> lea, read, vstore. */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x7f, 0x08};
        expect("movdqu store rc", lift(b, sizeof b) == 4);
        expect("movdqu store count", irb.nr == 3);
        expect("movdqu store last", op_is(&buf[2], PNO_IR_VSTORE));
    }

    /* movd xmm0, eax -> gpr_read, vun(insert32), write. */
    {
        static const uint8_t b[] = {0x66, 0x0f, 0x6e, 0xc0};
        expect("movd ins rc", lift(b, sizeof b) == 4);
        expect("movd ins count", irb.nr == 3);
        expect("movd ins gpr read", op_is(&buf[0], PNO_IR_GPR_READ) && buf[0].r0 == PNO_REG_RAX);
        expect("movd ins vun", op_is(&buf[1], PNO_IR_VUN) && buf[1].lanes == 32);
        expect("movd ins write", op_is(&buf[2], PNO_IR_VEC_WRITE) && buf[2].r0 == PNO_REG_XMM0);
    }

    /* movd eax, xmm0 -> vec read, gpr write (extract 32). */
    {
        static const uint8_t b[] = {0x66, 0x0f, 0x7e, 0xc0};
        expect("movd ext rc", lift(b, sizeof b) == 4);
        expect("movd ext count", irb.nr == 2);
        expect("movd ext read", op_is(&buf[0], PNO_IR_VEC_READ) && buf[0].r0 == PNO_REG_XMM0);
        expect("movd ext write", op_is(&buf[1], PNO_IR_GPR_WRITE) && buf[1].lanes == 32);
    }

    /* pshufd xmm1, xmm0, 0xe1 -> read, vun(imm), write. */
    {
        static const uint8_t b[] = {0x66, 0x0f, 0x70, 0xc8, 0xe1};
        expect("pshufd rc", lift(b, sizeof b) == 5);
        expect("pshufd count", irb.nr == 3);
        expect("pshufd vun imm", op_is(&buf[1], PNO_IR_VUN) && buf[1].imm == 0xe1);
        expect("pshufd write xmm1", op_is(&buf[2], PNO_IR_VEC_WRITE) && buf[2].r0 == PNO_REG_XMM1);
    }


    /* addss xmm0, xmm1: scalar float low-lane VBIN(32). */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x58, 0xc1};
        expect("addss rc", lift(b, sizeof b) == 4);
        expect("addss count", irb.nr == 4);
        expect("addss vbin", op_is(&buf[2], PNO_IR_VBIN)
             && buf[2].sub == PNO_OP_ADDSS && buf[2].lanes == 32);
    }

    /* addsd xmm0, xmm1: scalar double VBIN(64). */
    {
        static const uint8_t b[] = {0xf2, 0x0f, 0x58, 0xc1};
        expect("addsd rc", lift(b, sizeof b) == 4);
        expect("addsd lanes", op_is(&buf[2], PNO_IR_VBIN) && buf[2].lanes == 64);
    }

    /* xorps xmm0, xmm0: whole-register float bitwise. */
    {
        static const uint8_t b[] = {0x0f, 0x57, 0xc0};
        expect("xorps rc", lift(b, sizeof b) == 3);
        expect("xorps lanes", op_is(&buf[2], PNO_IR_VBIN)
             && buf[2].sub == PNO_OP_XORPS && buf[2].lanes == 128);
    }

    /* comiss xmm0, xmm1: FCMP sets flags, no vec write. */
    {
        static const uint8_t b[] = {0x0f, 0x2f, 0xc1};
        expect("comiss rc", lift(b, sizeof b) == 3);
        expect("comiss count", irb.nr == 3);
        expect("comiss fcmp", op_is(&buf[2], PNO_IR_FCMP)
             && buf[2].sub == PNO_OP_COMISS && buf[2].lanes == 32);
    }

    /* cvtsi2ss xmm0, eax: read dst, read gpr, VBIN(32) merge. */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x2a, 0xc0};
        expect("cvtsi2ss rc", lift(b, sizeof b) == 4);
        expect("cvtsi2ss count", irb.nr == 4);
        expect("cvtsi2ss gpr", op_is(&buf[1], PNO_IR_GPR_READ) && buf[1].r0 == PNO_REG_RAX);
        expect("cvtsi2ss vbin", op_is(&buf[2], PNO_IR_VBIN)
             && buf[2].sub == PNO_OP_CVTSI2SS && buf[2].lanes == 32);
    }

    /* cvttss2si eax, xmm0: read, VUN(32), GPR_WRITE. */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x2c, 0xc0};
        expect("cvttss2si rc", lift(b, sizeof b) == 4);
        expect("cvttss2si count", irb.nr == 3);
        expect("cvttss2si vun", op_is(&buf[1], PNO_IR_VUN)
             && buf[1].sub == PNO_OP_CVTTSS2SI && buf[1].lanes == 32);
        expect("cvttss2si gpr", op_is(&buf[2], PNO_IR_GPR_WRITE) && buf[2].r0 == PNO_REG_RAX);
    }

    /* movss xmm0, dword [rax]: lea, vload(32), read dst, vbin merge, write. */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x10, 0x00};
        expect("movss ld rc", lift(b, sizeof b) == 4);
        expect("movss ld count", irb.nr == 5);
        expect("movss ld vload32", op_is(&buf[1], PNO_IR_VLOAD) && buf[1].lanes == 32);
        expect("movss ld merge", op_is(&buf[3], PNO_IR_VBIN)
             && buf[3].sub == PNO_OP_MOVSS && buf[3].lanes == 32);
    }

    /* movss dword [rax], xmm0: lea, read, VUN extract, vstore(32). */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x11, 0x00};
        expect("movss st rc", lift(b, sizeof b) == 4);
        expect("movss st count", irb.nr == 4);
        expect("movss st vun", op_is(&buf[1], PNO_IR_VUN) && buf[1].lanes == 32);
        expect("movss st vstore", op_is(&buf[3], PNO_IR_VSTORE) && buf[3].lanes == 32);
    }

    /* movss xmm1, xmm0 reg,reg: low-lane replace keeps upper -> VBIN(32). */
    {
        static const uint8_t b[] = {0xf3, 0x0f, 0x10, 0xc8};
        expect("movss rr rc", lift(b, sizeof b) == 4);
        expect("movss rr vbin", op_is(&buf[2], PNO_IR_VBIN)
             && buf[2].sub == PNO_OP_MOVSS && buf[2].lanes == 32);
    }
    {
        static const uint8_t b[] = {0x66, 0x0f, 0xfe, 0x08};
        expect("paddd mem rc", lift(b, sizeof b) == 4);
        expect("paddd mem count", irb.nr == 5);
        expect("paddd vbin lanes", op_is(&buf[3], PNO_IR_VBIN) && buf[3].lanes == 32);
    }

    /* Unsupported guest (VEX VROUNDSS): decodes but the lifter declines. */
    {
        static const uint8_t b[] = {0xc4, 0xe3, 0x79, 0x0a, 0xd8, 0x0b};
        expect("vroundss declined", lift(b, sizeof b) == -102);
    }

    if (failures) {
        fprintf(stderr, "%d lift check(s) FAILED\n", failures);
        return 1;
    }
    printf("[PASS] sse_lift\n");
    return 0;
}
