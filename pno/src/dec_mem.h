/* Shared checked ModRM address parsing for scalar and vector decoding. */
#ifndef PNO_DEC_MEM_H
#define PNO_DEC_MEM_H

#include "dec_read.h"

static __attribute__((noinline, cold)) int pno_modrm_addr16(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t mod, uint8_t rm, pno_ins_t *out) {
    pno_reg_t m_base = PNO_REG_NONE;
    pno_reg_t m_index = PNO_REG_NONE;
    int64_t m_disp = 0;
    int rc;

    switch (rm) {
    case 0:
        m_base = PNO_REG_RBX;
        m_index = PNO_REG_RSI;
        break;
    case 1:
        m_base = PNO_REG_RBX;
        m_index = PNO_REG_RDI;
        break;
    case 2:
        m_base = PNO_REG_RBP;
        m_index = PNO_REG_RSI;
        break;
    case 3:
        m_base = PNO_REG_RBP;
        m_index = PNO_REG_RDI;
        break;
    case 4:
        m_base = PNO_REG_RSI;
        break;
    case 5:
        m_base = PNO_REG_RDI;
        break;
    case 6:
        if (mod == 0) {
            uint16_t disp;

            rc = pno_tx_read_u16(tx, &disp);
            if (rc)
                return rc;
            m_disp = disp;
            goto commit;
        }
        m_base = PNO_REG_RBP;
        break;
    case 7:
        m_base = PNO_REG_RBX;
        break;
    }

    if (mod == 1) {
        int8_t disp;

        rc = pno_tx_read_i8(tx, &disp);
        if (rc)
            return rc;
        m_disp = disp;
    } else if (mod == 2) {
        int16_t disp;

        rc = pno_tx_read_i16(tx, &disp);
        if (rc)
            return rc;
        m_disp = disp;
    }

commit:
    tx->has_mem = 1;
    out->mem_base = m_base;
    out->mem_index = m_index;
    out->mem_segment = pfx->seg;
    out->mem_flags = 0; /* addr_width=16 (0), scale=1 (0), element_width=0, broadcast=0 */
    out->mem_disp = m_disp;
    return 0;
}

#define PNO_ADDR32_FN pno_modrm_addr32_64
#define PNO_SIB_PAIR8 0
#define PNO_SIB_PAIR32 0
#include "dec_addr32_64.def"
#undef PNO_SIB_PAIR32
#undef PNO_SIB_PAIR8
#undef PNO_ADDR32_FN

static inline void pno_modrm_mem_init(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t addr_width, pno_ins_t *out) {
    tx->has_mem = 1;
    out->mem_base = PNO_REG_NONE;
    out->mem_index = PNO_REG_NONE;
    out->mem_segment = pfx->seg;
    out->mem_flags = (uint8_t)((addr_width >> 5) & 3u);
    out->mem_disp = 0;
}

/* Shared memory r/m parser. Scalar callers can keep it out of line; vector
 * emitters see the body so checked reads and temporary fields can fold.
 * Commits directly to out->mem_* only after all fallible reads succeed. */
static int pno_modrm_mem(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t addr_width, pno_ins_t *out) {
    if (__builtin_expect(addr_width == 16, 0))
        return pno_modrm_addr16(tx, pfx, mod, rm, out);
    return pno_modrm_addr32_64(tx, pfx, mode, mod, rm, addr_width, out);
}

/*
 * Resolve the r/m operand directly into a flat instruction slot. The
 * register case inlines at every call site; only the address decode is a
 * real call.
 */
static inline int pno_modrm_rm_to(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t reg_width, uint8_t addr_width, pno_ins_t *out, unsigned idx) {
    if (mod == 3) {
        out->opd_kind[idx] = PNO_OPD_REG;
        out->reg[idx] = reg_width == 8 ? pno_reg8(pfx, rm, pfx->rex & PNO_REX_B)
                                       : pno_gpr(pfx->rex & PNO_REX_B, rm);
        return 0;
    }
    int rc = pno_modrm_mem(tx, pfx, mode, mod, rm, addr_width, out);
    if (rc)
        return rc;
    out->opd_kind[idx] = PNO_OPD_MEM;
    return 0;
}

/* The caller has established a RIP/EIP base. Use that classification
 * without reloading it from the memory payload. */
static inline int64_t pno_ip_rel_disp(
    uint64_t start_ip, uint8_t len, int64_t disp, pno_reg_t base) {
    if (base == PNO_REG_EIP)
        return (int64_t)(uint32_t)(start_ip + len + (uint64_t)disp);
    return (int64_t)(start_ip + len + (uint64_t)disp);
}

static inline __attribute__((always_inline)) void pno_fixup_ip_rel(
    pno_ins_t *out, uint64_t start_ip, uint8_t len) {
    pno_reg_t base = out->mem_base;
    if (__builtin_expect(base == PNO_REG_RIP || base == PNO_REG_EIP, 0))
        out->mem_disp = pno_ip_rel_disp(start_ip, len, out->mem_disp, base);
}

#endif
