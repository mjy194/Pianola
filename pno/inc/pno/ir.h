#ifndef PNO_IR_H
#define PNO_IR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Virtual value identifier; its final representation is not yet frozen. */
typedef uint32_t pno_irv_t;

/*
 * IR opcodes for the first lifter slice (SSE integer/move/shuffle). The set
 * grows per implemented guest family; nothing here is frozen ABI.
 */
typedef enum pno_irop {
    PNO_IR_NOP = 0,
    PNO_IR_GPR_READ,   /* d  = gpr[r0]                        */
    PNO_IR_GPR_WRITE,  /* gpr[r0] = a                         */
    PNO_IR_VEC_READ,   /* d  = vec[r0]                        */
    PNO_IR_VEC_WRITE,  /* vec[r0] = a                         */
    PNO_IR_LEA,        /* d  = r0 + r2*scale + imm            */
    PNO_IR_VLOAD,      /* d  = mem[a], lane width = lanes     */
    PNO_IR_VSTORE,     /* mem[a] = b, lane width = lanes      */
    PNO_IR_VBIN,       /* d  = sub(a, b)  element-wise        */
    PNO_IR_VUN,        /* d  = sub(a), imm carries immediates */
    PNO_IR_FCMP,       /* flags = sub(a, b); lanes picks the lane width */
} pno_irop_t;

/* One three-address IR instruction. Fixed-size, no heap per instruction. */
typedef struct pno_ir {
    uint8_t op;    /* pno_irop_t */
    uint16_t sub;  /* guest pno_op semantic for VBIN/VUN/FCMP, else unused */
    uint8_t lanes; /* element lane width in bits for vector ops */
    uint8_t scale; /* LEA index scale (1/2/4/8), else 0 */
    uint16_t r0;   /* primary guest register (or LEA base), PNO_REG_* */
    uint16_t r2;   /* LEA index register, PNO_REG_NONE if absent */
    pno_irv_t a;   /* first source value */
    pno_irv_t b;   /* second source value */
    pno_irv_t d;   /* destination value; 0 = none (stores/writes) */
    int64_t imm;   /* LEA displacement or VUN immediate */
} pno_ir_t;

/* Minimal builder state for an IR stream. */
typedef struct pno_irb {
    pno_ir_t *buf;
    uint32_t nr;
    uint32_t cap;

    pno_irv_t tmp;
} pno_irb_t;

/* Bind external storage; returns false on NULL buffer or zero capacity. */
int pno_irb_init(pno_irb_t *b, pno_ir_t *buf, uint32_t cap);

/* Append one IR instruction to the current stream; NULL when full. */
pno_ir_t *pno_irb_emit(pno_irb_t *b);

/* Allocate the next virtual value identifier. */
pno_irv_t pno_irb_tmp(pno_irb_t *b);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PNO_IR_H */
