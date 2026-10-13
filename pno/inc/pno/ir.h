#ifndef PNO_IR_H
#define PNO_IR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Virtual value identifier; its final representation is not yet frozen. */
typedef uint32_t pno_irv_t;

/* IR instruction layout remains private until the opcode set is settled. */
typedef struct pno_ir pno_ir_t;

/* Minimal builder state for an IR stream. */
typedef struct pno_irb {
    pno_ir_t *buf;
    uint32_t nr;
    uint32_t cap;

    pno_irv_t tmp;
} pno_irb_t;

/* Append one IR instruction to the current stream. */
pno_ir_t *pno_irb_emit(pno_irb_t *b);

/* Allocate the next virtual value identifier. */
pno_irv_t pno_irb_tmp(pno_irb_t *b);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PNO_IR_H */
