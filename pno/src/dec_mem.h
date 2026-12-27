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

static inline void pno_modrm_mem_init(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t addr_width, pno_mem_t *mem) {
    tx->has_mem = 1;
    mem->base = PNO_REG_NONE;
    mem->index = PNO_REG_NONE;
    mem->segment = pfx->seg;
    mem->addr_width = addr_width;
    mem->scale = 1;
    mem->element_width = 0;
    mem->broadcast = 0;
    mem->disp = 0;
}

static inline void pno_ins_set_mem(pno_ins_t *out, unsigned idx, const pno_mem_t *mem) {
    out->opd_kind[idx] = PNO_OPD_MEM;
    out->mem_flags = pno_mem_flags_pack(mem->addr_width, mem->scale,
                                        mem->element_width, mem->broadcast);
    out->mem_base = mem->base;
    out->mem_index = mem->index;
    out->mem_segment = mem->segment;
    out->mem_disp = mem->disp;
}

/* Shared memory r/m parser. Scalar callers can keep it out of line; vector
 * emitters see the body so checked reads and temporary fields can fold. */
static int pno_modrm_mem(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t addr_width, pno_mem_t *mem) {
    int rc;

    pno_modrm_mem_init(tx, pfx, addr_width, mem);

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

#endif
