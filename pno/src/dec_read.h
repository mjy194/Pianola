/* Shared checked input reads for scalar and vector decoding. */
#ifndef PNO_DEC_READ_H
#define PNO_DEC_READ_H

#include "dec_internal.h"
#include <string.h>

static inline int pno_tx_read_u16(pno_dec_tx_t *tx, uint16_t *out) {
    if ((size_t)(tx->cur - tx->start) + 2 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < 2)
        return PNO_DEC_TRUNCATED;
    memcpy(out, tx->cur, 2);
    tx->cur += 2;
    return 0;
}

static inline int pno_tx_read_u32(pno_dec_tx_t *tx, uint32_t *out) {
    if ((size_t)(tx->cur - tx->start) + 4 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < 4)
        return PNO_DEC_TRUNCATED;
    memcpy(out, tx->cur, 4);
    tx->cur += 4;
    return 0;
}

static inline int pno_tx_read_u64(pno_dec_tx_t *tx, uint64_t *out) {
    if ((size_t)(tx->cur - tx->start) + 8 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < 8)
        return PNO_DEC_TRUNCATED;
    memcpy(out, tx->cur, 8);
    tx->cur += 8;
    return 0;
}

static inline int pno_tx_read_i8(pno_dec_tx_t *tx, int8_t *out) {
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if (tx->cur >= tx->end)
        return PNO_DEC_TRUNCATED;
    *out = (int8_t)*tx->cur++;
    return 0;
}

static inline int pno_tx_read_i16(pno_dec_tx_t *tx, int16_t *out) {
    if ((size_t)(tx->cur - tx->start) + 2 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < 2)
        return PNO_DEC_TRUNCATED;
    memcpy(out, tx->cur, 2);
    tx->cur += 2;
    return 0;
}

static inline int pno_tx_read_i32(pno_dec_tx_t *tx, int32_t *out) {
    if ((size_t)(tx->cur - tx->start) + 4 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < 4)
        return PNO_DEC_TRUNCATED;
    memcpy(out, tx->cur, 4);
    tx->cur += 4;
    return 0;
}

#endif
