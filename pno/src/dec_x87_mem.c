/* Isolate the m80 result constructor from established vector/x87 layouts. */
#include "dec_internal.h"
#include "dec_mem.h"

typedef uint64_t pno_x87_m80_block_t __attribute__((vector_size(16)));

_Static_assert(sizeof(pno_ins_t) == 72 && offsetof(pno_ins_t, ip) == 0
               && offsetof(pno_ins_t, opd_kind) == 19
               && offsetof(pno_ins_t, opd) == 24
               && offsetof(pno_ins_t, mem) == 56 && PNO_OPD_NONE == 0,
               "m80 block stores require the 72-byte instruction layout");
_Static_assert(sizeof(pno_mem_t) == 16 && offsetof(pno_mem_t, base) == 0
               && offsetof(pno_mem_t, index) == 1 && offsetof(pno_mem_t, segment) == 2
               && offsetof(pno_mem_t, addr_width) == 3 && offsetof(pno_mem_t, scale) == 4
               && offsetof(pno_mem_t, element_width) == 5
               && offsetof(pno_mem_t, broadcast) == 6 && offsetof(pno_mem_t, disp) == 8,
               "m80 block stores require the 16-byte memory layout");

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
    pno_mem_t mem;
    int rc = pno_modrm_mem(tx, pfx, mode,
                          (uint8_t)(modrm >> 6), (uint8_t)(modrm & 7),
                          pno_address_width(mode, pfx), &mem);
    if (rc)
        return rc;
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    pno_reg_t base = mem.base;
    if (base == PNO_REG_RIP || base == PNO_REG_EIP)
        mem.disp = pno_ip_rel_disp(ip, len, mem.disp, base);
    uint32_t kinds = PNO_OPD_MEM;
    memcpy((uint8_t *)out + offsetof(pno_ins_t, opd_kind), &kinds, sizeof(kinds));
    /* Compose fields instead of loading the packed temporary: this lets the
     * compiler keep address components in registers until the wide store. */
    uint64_t address = (uint64_t)mem.base
        | ((uint64_t)mem.index << 8)
        | ((uint64_t)mem.segment << 16)
        | ((uint64_t)mem.addr_width << 24)
        | ((uint64_t)mem.scale << 32);
    pno_x87_store_block(out, offsetof(pno_ins_t, mem), address, (uint64_t)mem.disp);
    return len;
}
