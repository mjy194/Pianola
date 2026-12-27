/* Shared checked ModRM address parsing for scalar and vector decoding. */
#ifndef PNO_DEC_MEM_H
#define PNO_DEC_MEM_H

#include "dec_read.h"

static int pno_modrm_addr16(
    pno_dec_tx_t *tx, uint8_t mod, uint8_t rm, pno_mem_t *mem) {
    int rc;

    switch (rm) {
    case 0:
        mem->base = PNO_REG_RBX;
        mem->index = PNO_REG_RSI;
        break;
    case 1:
        mem->base = PNO_REG_RBX;
        mem->index = PNO_REG_RDI;
        break;
    case 2:
        mem->base = PNO_REG_RBP;
        mem->index = PNO_REG_RSI;
        break;
    case 3:
        mem->base = PNO_REG_RBP;
        mem->index = PNO_REG_RDI;
        break;
    case 4:
        mem->base = PNO_REG_RSI;
        break;
    case 5:
        mem->base = PNO_REG_RDI;
        break;
    case 6:
        if (mod == 0) {
            uint16_t disp;

            rc = pno_tx_read_u16(tx, &disp);
            if (rc)
                return rc;
            mem->disp = disp;
            return 0;
        }
        mem->base = PNO_REG_RBP;
        break;
    case 7:
        mem->base = PNO_REG_RBX;
        break;
    }

    if (mod == 1) {
        int8_t disp;

        rc = pno_tx_read_i8(tx, &disp);
        if (rc)
            return rc;
        mem->disp = disp;
    } else if (mod == 2) {
        int16_t disp;

        rc = pno_tx_read_i16(tx, &disp);
        if (rc)
            return rc;
        mem->disp = disp;
    }
    return 0;
}

#define PNO_ADDR32_FN pno_modrm_addr32_64
#define PNO_SIB_PAIR8 0
#define PNO_SIB_PAIR32 0
#include "dec_addr32_64.def"
#undef PNO_SIB_PAIR32
#undef PNO_SIB_PAIR8
#undef PNO_ADDR32_FN

static inline pno_mem_t *pno_modrm_mem_init(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t addr_width, pno_opd_t *opd) {
    pno_mem_t *mem;
    opd->kind = PNO_OPD_MEM;
    mem = &opd->value.mem;
    tx->has_mem = 1;
    mem->base = PNO_REG_NONE;
    mem->index = PNO_REG_NONE;
    mem->segment = pfx->seg;
    mem->addr_width = addr_width;
    mem->scale = 1;
    mem->element_width = 0;
    mem->broadcast = 0;
    mem->disp = 0;
    return mem;
}

/* Shared memory r/m parser. Scalar callers can keep it out of line; vector
 * emitters see the body so checked reads and temporary fields can fold. */
static int pno_modrm_mem(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t addr_width, pno_opd_t *opd) {
    pno_mem_t *mem;
    int rc;

    mem = pno_modrm_mem_init(tx, pfx, addr_width, opd);

    if (addr_width == 16)
        rc = pno_modrm_addr16(tx, mod, rm, mem);
    else
        rc = pno_modrm_addr32_64(tx, pfx, mode, mod, rm, addr_width, mem);
    return rc;
}

/* The caller has established a RIP/EIP base. Use that classification
 * without reloading it from the memory payload. */
static inline int64_t pno_ip_rel_disp(
    uint64_t start_ip, uint8_t len, int64_t disp, pno_reg_t base) {
    if (base == PNO_REG_EIP)
        return (int64_t)(uint32_t)(start_ip + len + (uint64_t)disp);
    return (int64_t)(start_ip + len + (uint64_t)disp);
}

/* Lightweight ModRM memory skipper for probe mode. Matches pno_modrm_addr16
 * and pno_modrm_addr32_64 byte counts and TOO_LONG-before-TRUNCATED order. */
static inline int pno_probe_skip_mem(
    pno_dec_tx_t *tx, uint8_t mod, uint8_t rm, uint8_t addr_width) {
    const uint8_t *cur = tx->cur;
    const uint8_t *start = tx->start;
    const uint8_t *end = tx->end;
    if (addr_width == 16) {
        size_t need = 0;
        if (mod == 1)
            need = 1;
        else if (mod == 2 || (mod == 0 && rm == 6))
            need = 2;
        if (need) {
            if ((size_t)(cur - start) + need > PNO_MAX_INSN_LEN)
                return PNO_DEC_TOO_LONG;
            if ((size_t)(end - cur) < need)
                return PNO_DEC_TRUNCATED;
            tx->cur = cur + need;
        }
        return 0;
    }
    int disp32 = 0;
    if (rm == 4) {
        if ((size_t)(cur - start) >= PNO_MAX_INSN_LEN)
            return PNO_DEC_TOO_LONG;
        if (cur >= end)
            return PNO_DEC_TRUNCATED;
        uint8_t sib = *cur++;
        if ((sib & 7) == 5 && mod == 0)
            disp32 = 1;
    } else if (rm == 5 && mod == 0) {
        disp32 = 1;
    }
    if (mod == 1) {
        if ((size_t)(cur - start) >= PNO_MAX_INSN_LEN)
            return PNO_DEC_TOO_LONG;
        if (cur >= end)
            return PNO_DEC_TRUNCATED;
        cur++;
    } else if (mod == 2 || disp32) {
        if ((size_t)(cur - start) + 4 > PNO_MAX_INSN_LEN)
            return PNO_DEC_TOO_LONG;
        if ((size_t)(end - cur) < 4)
            return PNO_DEC_TRUNCATED;
        cur += 4;
    }
    tx->cur = cur;
    return 0;
}

#endif
