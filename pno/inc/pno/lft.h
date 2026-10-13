#ifndef PNO_LFT_H
#define PNO_LFT_H

#include <pno/dec.h>
#include <pno/ir.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Lift one decoded instruction into the current IR stream. */
int pno_lft_one(const pno_ins_t *in, pno_irb_t *b);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PNO_LFT_H */
