/*
 * SSE lifter: pno_ins_t -> IR for the SSE integer/move/shuffle slice.
 *
 * Dispatch is on the guest pno_op (the Decode->Lift contract key); the
 * operand pattern comes from the decoded operand kinds. Vector binaries
 * become VBIN with the guest op carried in `sub`, so the backend keeps the
 * element-wise semantics without the lifter inventing a parallel opcode
 * namespace. Unsupported guests return 0 and the caller stops the block.
 */
#include <pno/lft.h>

#include <string.h>

/* ---- builder ---- */

int pno_irb_init(pno_irb_t *b, pno_ir_t *buf, uint32_t cap) {
    if (!b || !buf || !cap)
        return 0;
    b->buf = buf;
    b->nr = 0;
    b->cap = cap;
    b->tmp = 0;
    return 1;
}

pno_ir_t *pno_irb_emit(pno_irb_t *b) {
    if (!b || b->nr >= b->cap)
        return NULL;
    pno_ir_t *ir = &b->buf[b->nr++];
    memset(ir, 0, sizeof(*ir));
    return ir;
}

pno_irv_t pno_irb_tmp(pno_irb_t *b) {
    return ++b->tmp;
}

/* ---- emit helpers (patterns that already repeat across SSE forms) ---- */

static pno_irv_t emit_gpr_read(pno_irb_t *b, uint16_t reg) {
    pno_ir_t *ir = pno_irb_emit(b);
    if (!ir)
        return 0;
    ir->op = PNO_IR_GPR_READ;
    ir->r0 = reg;
    return ir->d = pno_irb_tmp(b);
}

static pno_irv_t emit_vec_read(pno_irb_t *b, uint16_t reg) {
    pno_ir_t *ir = pno_irb_emit(b);
    if (!ir)
        return 0;
    ir->op = PNO_IR_VEC_READ;
    ir->r0 = reg;
    return ir->d = pno_irb_tmp(b);
}

static int emit_vec_write(pno_irb_t *b, uint16_t reg, pno_irv_t v) {
    pno_ir_t *ir = pno_irb_emit(b);
    if (!ir)
        return 0;
    ir->op = PNO_IR_VEC_WRITE;
    ir->r0 = reg;
    ir->a = v;
    return 1;
}

/* LEA-style address: base + index*scale + disp. */
static pno_irv_t emit_lea(pno_irb_t *b, const pno_mem_t *m) {
    pno_ir_t *ir = pno_irb_emit(b);
    if (!ir)
        return 0;
    ir->op = PNO_IR_LEA;
    ir->r0 = m->base;
    ir->r2 = m->index;
    ir->scale = m->scale;
    ir->imm = m->disp;
    return ir->d = pno_irb_tmp(b);
}

static pno_irv_t emit_vload(pno_irb_t *b, pno_irv_t addr, uint8_t lanes) {
    pno_ir_t *ir = pno_irb_emit(b);
    if (!ir)
        return 0;
    ir->op = PNO_IR_VLOAD;
    ir->a = addr;
    ir->lanes = lanes;
    return ir->d = pno_irb_tmp(b);
}

static int emit_vstore(pno_irb_t *b, pno_irv_t addr, pno_irv_t v, uint8_t lanes) {
    pno_ir_t *ir = pno_irb_emit(b);
    if (!ir)
        return 0;
    ir->op = PNO_IR_VSTORE;
    ir->a = addr;
    ir->b = v;
    ir->lanes = lanes;
    return 1;
}

/* Element width in bits for an SSE integer/boolean op family. */
static uint8_t sse_lane_bits(pno_op_t op) {
    switch (op) {
    case PNO_OP_PADDB: case PNO_OP_PSUBB: case PNO_OP_PSUBUSB:
    case PNO_OP_PCMPEQB: case PNO_OP_PCMPGTB:
    case PNO_OP_PMINUB: case PNO_OP_PMAXUB:
    case PNO_OP_PUNPCKLBW: case PNO_OP_PUNPCKHBW:
        return 8;
    case PNO_OP_PUNPCKLWD: case PNO_OP_PUNPCKHWD:
    case PNO_OP_PSHUFLW:
        return 16;
    case PNO_OP_PADDD: case PNO_OP_PSUBD:
    case PNO_OP_PCMPEQD:
    case PNO_OP_PUNPCKLDQ: case PNO_OP_PUNPCKHDQ:
    case PNO_OP_PSHUFD:
    case PNO_OP_MOVD:
        return 32;
    case PNO_OP_ADDSS: case PNO_OP_SUBSS: case PNO_OP_MULSS: case PNO_OP_DIVSS:
    case PNO_OP_COMISS: case PNO_OP_UCOMISS:
    case PNO_OP_CVTSI2SS: case PNO_OP_CVTSS2SD:
    case PNO_OP_MOVSS: case PNO_OP_ROUNDSS:
        return 32;
    case PNO_OP_ADDSD: case PNO_OP_SUBSD: case PNO_OP_MULSD: case PNO_OP_DIVSD:
    case PNO_OP_COMISD: case PNO_OP_UCOMISD:
    case PNO_OP_CVTSI2SD:
    case PNO_OP_MOVSD: case PNO_OP_ROUNDSD:
        return 64;
    case PNO_OP_PADDQ: case PNO_OP_PSUBQ:
    case PNO_OP_PUNPCKLQDQ: case PNO_OP_PUNPCKHQDQ:
    case PNO_OP_MOVQ:
        return 64;
    default:
        return 128; /* whole-register semantics (PAND/PXOR/moves) */
    }
}

/* Guest ops this slice lifts; everything else returns 0. */
static int sse_supported(pno_op_t op) {
    switch (op) {
    case PNO_OP_PXOR: case PNO_OP_POR: case PNO_OP_PAND: case PNO_OP_PANDN:
    case PNO_OP_PADDB: case PNO_OP_PADDD: case PNO_OP_PADDQ:
    case PNO_OP_PSUBUSB: case PNO_OP_PSUBB: case PNO_OP_PSUBD: case PNO_OP_PSUBQ:
    case PNO_OP_PCMPEQB: case PNO_OP_PCMPEQD: case PNO_OP_PCMPGTB:
    case PNO_OP_PMINUB: case PNO_OP_PMAXUB:
    case PNO_OP_PUNPCKLBW: case PNO_OP_PUNPCKLWD: case PNO_OP_PUNPCKLDQ:
    case PNO_OP_PUNPCKHBW: case PNO_OP_PUNPCKHWD: case PNO_OP_PUNPCKHDQ:
    case PNO_OP_PUNPCKLQDQ: case PNO_OP_PUNPCKHQDQ:
    case PNO_OP_MOVDQA: case PNO_OP_MOVDQU:
    case PNO_OP_MOVAPS: case PNO_OP_MOVUPS: case PNO_OP_MOVAPD:
    case PNO_OP_MOVD: case PNO_OP_MOVQ:
    case PNO_OP_PSHUFD: case PNO_OP_PSHUFLW:
    case PNO_OP_PMOVMSKB:
    /* Scalar float arithmetic: only the low lane participates. */
    case PNO_OP_ADDSS: case PNO_OP_SUBSS: case PNO_OP_MULSS: case PNO_OP_DIVSS:
    case PNO_OP_ADDSD: case PNO_OP_SUBSD: case PNO_OP_MULSD: case PNO_OP_DIVSD:
    /* Bitwise float: whole-register, same as integer PAND/PXOR. */
    case PNO_OP_XORPS: case PNO_OP_XORPD:
    case PNO_OP_ANDPS: case PNO_OP_ANDPD:
    case PNO_OP_ORPS: case PNO_OP_ORPD:
    /* Compares that set EFLAGS. */
    case PNO_OP_COMISS: case PNO_OP_UCOMISS:
    case PNO_OP_COMISD: case PNO_OP_UCOMISD:
    /* Conversions. */
    case PNO_OP_CVTSI2SS: case PNO_OP_CVTSI2SD:
    case PNO_OP_CVTTSS2SI:
    case PNO_OP_CVTSS2SD:
    /* Scalar moves and rounding. */
    case PNO_OP_MOVSS: case PNO_OP_MOVSD:
    case PNO_OP_ROUNDSS: case PNO_OP_ROUNDSD:
        return 1;
    default:
        return 0;
    }
}
int pno_lft_one(const pno_ins_t *in, pno_irb_t *b) {
    if (!in || !b)
        return 0;

    pno_op_t op = pno_form_info(in->form) ? pno_form_info(in->form)->op
                                          : PNO_OP_INVALID;
    if (!sse_supported(op))
        return 0;

    /* Source operand: vector register or memory. */
    const pno_opd_t *src = &in->opd[1];
    const pno_opd_t *dst = &in->opd[0];
    uint8_t lanes = sse_lane_bits(op);

    /* MOVD/MOVQ xmm<-gpr: insert lane 0 (zero-extended). */
    if ((op == PNO_OP_MOVD || op == PNO_OP_MOVQ)
        && dst->kind == PNO_OPD_REG && src->kind == PNO_OPD_REG
        && dst->value.reg >= PNO_REG_XMM0 && dst->value.reg < PNO_REG_K0) {
        pno_irv_t g = emit_gpr_read(b, src->value.reg);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!g || !ir)
            return 0;
        ir->op = PNO_IR_VUN;
        ir->sub = (uint16_t)op;
        ir->a = g;
        ir->lanes = op == PNO_OP_MOVD ? 32 : 64;
        ir->d = pno_irb_tmp(b);
        return emit_vec_write(b, dst->value.reg, ir->d);
    }

    /* MOVD/MOVQ gpr<-xmm: extract lane 0 into a GPR. */
    if ((op == PNO_OP_MOVD || op == PNO_OP_MOVQ)
        && dst->kind == PNO_OPD_REG && src->kind == PNO_OPD_REG
        && src->value.reg >= PNO_REG_XMM0 && src->value.reg < PNO_REG_K0) {
        pno_irv_t v = emit_vec_read(b, src->value.reg);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!v || !ir)
            return 0;
        ir->op = PNO_IR_GPR_WRITE;
        ir->r0 = dst->value.reg;
        ir->a = v;
        ir->lanes = op == PNO_OP_MOVD ? 32 : 64;
        return 1;
    }

    /* Pure register move family (MOVDQA/MOVDQU/MOVAPS/MOVUPS reg,reg). */
    if (op == PNO_OP_MOVDQA || op == PNO_OP_MOVDQU
        || op == PNO_OP_MOVAPS || op == PNO_OP_MOVUPS) {
        if (dst->kind == PNO_OPD_REG && src->kind == PNO_OPD_REG)
            return emit_vec_write(b, dst->value.reg,
                                  emit_vec_read(b, src->value.reg));
        /* Memory load: mem -> dst xmm. */
        if (dst->kind == PNO_OPD_REG && src->kind == PNO_OPD_MEM) {
            pno_irv_t addr = emit_lea(b, &src->value.mem);
            return emit_vec_write(b, dst->value.reg,
                                  emit_vload(b, addr, 128));
        }
        /* Memory store: src xmm -> mem. */
        if (dst->kind == PNO_OPD_MEM && src->kind == PNO_OPD_REG) {
            pno_irv_t addr = emit_lea(b, &dst->value.mem);
            return emit_vstore(b, addr, emit_vec_read(b, src->value.reg), 128);
        }
        return 0;
    }

    /* Scalar float compares set EFLAGS; no vector write. */
    if (op == PNO_OP_COMISS || op == PNO_OP_UCOMISS
        || op == PNO_OP_COMISD || op == PNO_OP_UCOMISD) {
        pno_irv_t a = emit_vec_read(b, dst->value.reg);
        pno_irv_t c = src->kind == PNO_OPD_REG
            ? emit_vec_read(b, src->value.reg)
            : emit_vload(b, emit_lea(b, &src->value.mem), sse_lane_bits(op));
        pno_ir_t *ir = pno_irb_emit(b);
        if (!a || !c || !ir)
            return 0;
        ir->op = PNO_IR_FCMP;
        ir->sub = (uint16_t)op;
        ir->a = a;
        ir->b = c;
        ir->lanes = sse_lane_bits(op);
        return 1;
    }

    /* cvtsi2ss/sd xmm, gpr: convert the GPR into the low lane; dst keeps
     * its upper lanes, so both inputs feed VBIN. */
    if (op == PNO_OP_CVTSI2SS || op == PNO_OP_CVTSI2SD) {
        pno_irv_t v = emit_vec_read(b, dst->value.reg);
        pno_irv_t g = emit_gpr_read(b, src->value.reg);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!v || !g || !ir)
            return 0;
        ir->op = PNO_IR_VBIN;
        ir->sub = (uint16_t)op;
        ir->a = v;
        ir->b = g;
        ir->d = pno_irb_tmp(b);
        ir->lanes = sse_lane_bits(op);
        return emit_vec_write(b, dst->value.reg, ir->d);
    }

    /* cvttss2si gpr, xmm/m32: truncating convert to a GPR. */
    if (op == PNO_OP_CVTTSS2SI) {
        pno_irv_t v = src->kind == PNO_OPD_REG
            ? emit_vec_read(b, src->value.reg)
            : emit_vload(b, emit_lea(b, &src->value.mem), 32);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!v || !ir)
            return 0;
        ir->op = PNO_IR_VUN;
        ir->sub = (uint16_t)op;
        ir->a = v;
        ir->lanes = 32;
        ir->d = pno_irb_tmp(b);
        pno_ir_t *w = pno_irb_emit(b);
        if (!w)
            return 0;
        w->op = PNO_IR_GPR_WRITE;
        w->r0 = dst->value.reg;
        w->a = ir->d;
        w->lanes = 32;
        return 1;
    }

    /* MOVSS/MOVSD: reg,reg replaces the low lane and keeps the rest;
     * memory forms insert/extract just the low lane. */
    if (op == PNO_OP_MOVSS || op == PNO_OP_MOVSD) {
        uint8_t lanes = sse_lane_bits(op);
        if (dst->kind == PNO_OPD_REG && src->kind == PNO_OPD_MEM) {
            pno_irv_t addr = emit_lea(b, &src->value.mem);
            pno_irv_t ld = emit_vload(b, addr, lanes);
            pno_irv_t v = emit_vec_read(b, dst->value.reg);
            pno_ir_t *ir = pno_irb_emit(b);
            if (!ld || !v || !ir)
                return 0;
            ir->op = PNO_IR_VBIN;
            ir->sub = (uint16_t)op;
            ir->a = v;   /* upper lanes from dst */
            ir->b = ld;  /* low lane from memory */
            ir->d = pno_irb_tmp(b);
            ir->lanes = lanes;
            return emit_vec_write(b, dst->value.reg, ir->d);
        }
        if (dst->kind == PNO_OPD_MEM && src->kind == PNO_OPD_REG) {
            pno_irv_t v = emit_vec_read(b, src->value.reg);
            pno_ir_t *ir = pno_irb_emit(b);
            if (!v || !ir)
                return 0;
            ir->op = PNO_IR_VUN;
            ir->sub = (uint16_t)op;
            ir->a = v;
            ir->lanes = lanes;
            ir->d = pno_irb_tmp(b);
            return emit_vstore(b, emit_lea(b, &dst->value.mem), ir->d, lanes);
        }
        /* reg,reg falls through to the generic VBIN below. */
    }

    /* ROUNDSS/ROUNDSd xmm, xmm/m, imm8. */
    if (op == PNO_OP_ROUNDSS || op == PNO_OP_ROUNDSD) {
        pno_irv_t v = emit_vec_read(b, dst->value.reg);
        pno_irv_t c = src->kind == PNO_OPD_REG
            ? emit_vec_read(b, src->value.reg)
            : emit_vload(b, emit_lea(b, &src->value.mem), sse_lane_bits(op));
        pno_ir_t *ir = pno_irb_emit(b);
        if (!v || !c || !ir)
            return 0;
        ir->op = PNO_IR_VBIN;
        ir->sub = (uint16_t)op;
        ir->a = v;
        ir->b = c;
        ir->d = pno_irb_tmp(b);
        ir->lanes = sse_lane_bits(op);
        ir->imm = (int64_t)in->opd[2].value.imm;
        return emit_vec_write(b, dst->value.reg, ir->d);
    }
    /* Immediate shuffle: VUN with the imm8 carried along. */
    if (op == PNO_OP_PSHUFD || op == PNO_OP_PSHUFLW) {
        pno_irv_t v = emit_vec_read(b, src->value.reg);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!v || !ir)
            return 0;
        ir->op = PNO_IR_VUN;
        ir->sub = (uint16_t)op;
        ir->a = v;
        ir->d = pno_irb_tmp(b);
        ir->imm = (int64_t)in->opd[2].value.imm;
        return emit_vec_write(b, dst->value.reg, ir->d);
    }

    /* PMOVMSKB gpr <- xmm: byte mask to GPR. */
    if (op == PNO_OP_PMOVMSKB) {
        pno_irv_t v = emit_vec_read(b, src->value.reg);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!v || !ir)
            return 0;
        ir->op = PNO_IR_VUN;
        ir->sub = (uint16_t)op;
        ir->a = v;
        ir->d = pno_irb_tmp(b);
        pno_ir_t *w = pno_irb_emit(b);
        if (!w)
            return 0;
        w->op = PNO_IR_GPR_WRITE;
        w->r0 = dst->value.reg;
        w->a = ir->d;
        return 1;
    }

    /* Generic element-wise binary: dst = sub(src, dst) with Intel operand
     * order already normalized by the decoder (dst is opd[0]). */
    {
        pno_irv_t a = dst->kind == PNO_OPD_REG ? emit_vec_read(b, dst->value.reg)
                                               : emit_vload(b, emit_lea(b, &dst->value.mem), 128);
        pno_irv_t c = src->kind == PNO_OPD_REG ? emit_vec_read(b, src->value.reg)
                                               : emit_vload(b, emit_lea(b, &src->value.mem), 128);
        pno_ir_t *ir = pno_irb_emit(b);
        if (!a || !c || !ir)
            return 0;
        ir->op = PNO_IR_VBIN;
        ir->sub = (uint16_t)op;
        ir->a = a;
        ir->b = c;
        ir->d = pno_irb_tmp(b);
        ir->lanes = lanes;
        return emit_vec_write(b, dst->value.reg, ir->d);
    }
}
