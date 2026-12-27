/* Isolate the m80 result constructor from established vector/x87 layouts. */
#include "dec_internal.h"
#include "dec_mem.h"

typedef uint64_t pno_x87_m80_block_t __attribute__((vector_size(16)));

_Static_assert(sizeof(pno_ins_t) == 56 && offsetof(pno_ins_t, ip) == 0
               && offsetof(pno_ins_t, vec_width) == 16 && offsetof(pno_ins_t, evex_b) == 18
               && offsetof(pno_ins_t, opd_kind) == 19 && offsetof(pno_ins_t, mem_flags) == 23
               && offsetof(pno_ins_t, reg) == 24 && offsetof(pno_ins_t, mem_base) == 32
               && offsetof(pno_ins_t, mem_index) == 34 && offsetof(pno_ins_t, mem_segment) == 36
               && offsetof(pno_ins_t, imm2) == 38 && offsetof(pno_ins_t, mem_disp) == 40
               && offsetof(pno_ins_t, imm) == 48 && PNO_OPD_NONE == 0,
               "m80 block stores require the 56-byte flat instruction layout");

static inline void pno_x87_store_block(pno_ins_t *out, size_t offset,
                                      uint64_t lo, uint64_t hi) {
    pno_x87_m80_block_t block = { lo, hi };
    memcpy((uint8_t *)out + offset, &block, sizeof(block));
}

/* Only selected legacy DB /5 and DB /7 memory rows reach here.
 * The original one-byte dispatcher commits the header; the general decoder
 * still owns the transaction buffer and its success copy. */
__attribute__((noinline, section(".pno_decode_x87"),
               optimize("align-jumps=1", "align-labels=1")))
int pno_x87_m80(pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t ip,
                pno_ins_t *out, uint8_t modrm, uint64_t info) {
    pno_dec_mode_t mode = (pno_dec_mode_t)(info >> 16);
    int rc = pno_modrm_mem(tx, pfx, mode,
                          (uint8_t)(modrm >> 6), (uint8_t)(modrm & 7),
                          pno_address_width(mode, pfx), out);
    if (rc)
        return rc;
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    pno_fixup_ip_rel(out, ip, len);
    uint64_t meta = ((uint64_t)PNO_OPD_MEM << 24) | ((uint64_t)out->mem_flags << 56);
    pno_x87_store_block(out, 16, meta, 0);
    out->imm2 = 0;
    out->imm = 0;
    return len;
}
