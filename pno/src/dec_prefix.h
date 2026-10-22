/* Checked prefix collection shared by scalar and bare-vector entries. */
#ifndef PNO_DEC_PREFIX_H
#define PNO_DEC_PREFIX_H

/* Inverted R/X/B bits map to REX.R/X/B. All three source bits
 * share one shift; W is supplied separately by the payload. */
static inline uint8_t pno_vector_rex(uint8_t inverted, uint8_t w) {
    return (uint8_t)(((inverted >> 5) & 7u) | (w << 3));
}

#define PNO_COLLECT_NAME pno_collect_pfx
#define PNO_COLLECT_BARE64 0
#include "dec_prefix_collect.def"
#undef PNO_COLLECT_BARE64
#undef PNO_COLLECT_NAME

/* Requires an empty prefix state, tx->cur == tx->start and C4/C5/62 first.
 * The same payload parsing and validation retain general-entry error order. */
#define PNO_COLLECT_NAME pno_collect_bare64_pfx
#define PNO_COLLECT_BARE64 1
#include "dec_prefix_collect.def"
#undef PNO_COLLECT_BARE64
#undef PNO_COLLECT_NAME

#endif
