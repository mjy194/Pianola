#include <pno/dec.h>

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr)                                                                  \
    do {                                                                             \
        if (!(expr)) {                                                               \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #expr); \
            return 1;                                                                \
        }                                                                            \
    } while (0)

static int decode(const uint8_t *bytes, size_t size, uint64_t ip, pno_ins_t *ins, pno_dec_t *dec) {
    if (!pno_dec_init(dec, bytes, size, ip, PNO_DEC_MODE_64))
        return PNO_DEC_ERROR;
    return pno_dec_decode(dec, ins);
}

static int test_rm_register_kinds(void) {
    const uint8_t add[] = { 0x01, 0xc8 };  /* add eax, ecx */
    const uint8_t mov8[] = { 0x88, 0xe0 }; /* mov al, ah */
    pno_dec_t dec;
    pno_ins_t ins;

    CHECK(decode(add, sizeof(add), 0x1000, &ins, &dec) == 2);
    CHECK(ins.form == PNO_FORM_ADD_RM32_R32);
    CHECK(ins.opd[0].kind == PNO_OPD_REG);
    CHECK(ins.opd[0].value.reg == PNO_REG_RAX);
    CHECK(ins.opd[1].kind == PNO_OPD_REG);
    CHECK(ins.opd[1].value.reg == PNO_REG_RCX);

    CHECK(decode(mov8, sizeof(mov8), 0x2000, &ins, &dec) == 2);
    CHECK(ins.form == PNO_FORM_MOV_RM8_R8);
    CHECK(ins.opd[0].kind == PNO_OPD_REG);
    CHECK(ins.opd[0].value.reg == PNO_REG_AL);
    CHECK(ins.opd[1].kind == PNO_OPD_REG);
    CHECK(ins.opd[1].value.reg == PNO_REG_AH);
    return 0;
}

static int test_rip_relative_wrap(void) {
    const uint8_t mov[] = { 0x8b, 0x05, 0x00, 0x00, 0x00, 0x80 };
    pno_dec_t dec;
    pno_ins_t ins;

    CHECK(decode(mov, sizeof(mov), UINT64_C(0x8000000000000000), &ins, &dec) == 6);
    CHECK(ins.opd[1].kind == PNO_OPD_MEM);
    CHECK(ins.opd[1].value.mem.base == PNO_REG_RIP);
    CHECK((uint64_t)ins.opd[1].value.mem.disp == UINT64_C(0x7fffffff80000006));
    return 0;
}

static int test_dense_opcode_ranges(void) {
    const uint8_t push[] = { 0x41, 0x50 };
    const uint8_t pop[] = { 0x41, 0x58 };
    const uint8_t mov[] = { 0x41, 0xb8, 0x78, 0x56, 0x34, 0x12 };
    const uint8_t jcc[] = { 0x75, 0x02 };
    pno_dec_t dec;
    pno_ins_t ins;

    CHECK(decode(push, sizeof(push), 0x3000, &ins, &dec) == 2);
    CHECK(ins.form == PNO_FORM_PUSH_R64);
    CHECK(ins.opd[0].value.reg == PNO_REG_R8);

    CHECK(decode(pop, sizeof(pop), 0x4000, &ins, &dec) == 2);
    CHECK(ins.form == PNO_FORM_POP_R64);
    CHECK(ins.opd[0].value.reg == PNO_REG_R8);

    CHECK(decode(mov, sizeof(mov), 0x5000, &ins, &dec) == 6);
    CHECK(ins.form == PNO_FORM_MOV_R32_IMM32);
    CHECK(ins.opd[0].value.reg == PNO_REG_R8);
    CHECK(ins.opd[1].value.imm == UINT64_C(0x12345678));

    CHECK(decode(jcc, sizeof(jcc), 0x6000, &ins, &dec) == 2);
    CHECK(ins.form == PNO_FORM_JCC_REL8);
    CHECK(ins.cc == PNO_CC_NE);
    CHECK(ins.opd[0].value.rel == UINT64_C(0x6004));
    return 0;
}

static int test_error_classification_and_rollback(void) {
    const uint8_t syscall[] = { 0x0f, 0x05 };
    const uint8_t imul[] = { 0x0f, 0xaf, 0xc1 };
    const uint8_t push_imm[] = { 0x6a, 0x01 };
    const uint8_t lea_reg[] = { 0x8d, 0xc0 };
    const uint8_t mov_bad_digit[] = { 0xc6, 0xc8, 0x00 };
    pno_dec_t dec;
    pno_ins_t before;
    pno_ins_t ins;

    memset(&ins, 0xa5, sizeof(ins));
    before = ins;
    CHECK(decode(syscall, sizeof(syscall), 0x7000, &ins, &dec) == PNO_DEC_UNSUPPORTED);
    CHECK(dec.p == syscall);
    CHECK(dec.ip == UINT64_C(0x7000));
    CHECK(memcmp(&ins, &before, sizeof(ins)) == 0);

    CHECK(decode(imul, sizeof(imul), 0x8000, &ins, &dec) == PNO_DEC_UNSUPPORTED);
    CHECK(decode(push_imm, sizeof(push_imm), 0x9000, &ins, &dec) == PNO_DEC_UNSUPPORTED);
    CHECK(decode(lea_reg, sizeof(lea_reg), 0xa000, &ins, &dec) == PNO_DEC_INVALID);
    CHECK(decode(mov_bad_digit, sizeof(mov_bad_digit), 0xb000, &ins, &dec) == PNO_DEC_INVALID);
    return 0;
}

int main(void) {
    CHECK(test_rm_register_kinds() == 0);
    CHECK(test_rip_relative_wrap() == 0);
    CHECK(test_dense_opcode_ranges() == 0);
    CHECK(test_error_classification_and_rollback() == 0);
    return 0;
}
