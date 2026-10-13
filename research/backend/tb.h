/* tb.h — 翻译块契约。分层见 DESIGN.md §2:
 *   A  所有 DBT 必须: 查找 / 有界单元 / 驻留 / 提交+慢出口 / 失效反向索引 / dispatcher
 *   B  选了链接才必须: 可补丁后继 / 反向边 / 可逆慢出口
 *   C  本产品编码 (same-ISA, 基本块, 页哈希, 全量冲刷, N=8)
 * A7 宿主PC→guestPC 是 Linux user-mode 产品必须, v1 结构体暂缺, M4 补.
 */
#ifndef DBT_TB_H
#define DBT_TB_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* ================= 配置 ================= */
#define TB_MAX_INSNS   512        /* A2 上限 (编码) */
#define TB_MAX_CHAIN   2          /* B1: 基本块最多两直接后继 */
#define TB_HOST_MAX    0xffffu    /* A2/A3 host 上限 */
#define TB_HASH_BITS   14         /* A1 编码 */
#define TB_CHAIN_N     8          /* 策略, 非能力 */

enum { TB_ST_OK = 0, TB_ST_INVALID = 1 };

/* A4 架构态. 布局是 same-ISA 业务编码. */
typedef struct GuestState {
    uint64_t gpr[16];             /* C: 与 x86 r64 对齐; gpr[15] 永不驻留 */
    uint64_t rip;
    uint32_t eflags;
    uint8_t  exit_why;            /* A4 慢出口原因: 0 普通 / 1 syscall / 2 stop */
} GuestState;

typedef enum {
    TB_EXIT_DIRECT = 1,           /* B1 可链 */
    TB_EXIT_INDIRECT,             /* A4 慢出口; v1 不进 B */
    TB_EXIT_SYSCALL,              /* A4 */
    TB_EXIT_STOP                  /* A4 */
} TBExitKind;

typedef struct TBExit {
    uint64_t guest_target;        /* DIRECT 的已知目标; 其它为 0 */
    uint16_t jmp_off;             /* E9 相对 tb host 的偏移 */
    uint8_t  kind;                /* TBExitKind, 槽内必为 DIRECT */
    uint8_t  patched;             /* 已链? unchain 用 */
} TBExit;

/* B2 反向边. 从未链接则为空, invalidate 退化为只摘表 (纯 A5). */
typedef struct PredRef {
    struct TB    *src;
    uint8_t       slot;
    struct PredRef *next;
} PredRef;

typedef struct TB {
    /* A1 */ uint64_t guest_pc;
    /* A1 */ uint32_t flags;               /* v1 恒 0, 槽必须留 */
    /* A2 */ uint16_t guest_size;
    /* A2 */ uint16_t n_insns;             /* 兼 A7/amber 预备 */

    /* A3 */ uint32_t host_off;
    /* A3 */ uint16_t host_size;
    /* A4 */ uint16_t cold_off;
    /* C  */ uint16_t hot_off;             /* same-ISA 链接入口, 非 A */

    /* B1 */ uint8_t  n_chain;
    /* A5 */ uint8_t  n_pages;
    /* A5 */ uint8_t  state;
    /* C  */ uint32_t exec_count;          /* 策略计数, 非 A */

    /* A5 */ uint64_t pages[2];
    /* B1 */ TBExit   chain[2];
    /* B2 */ PredRef *preds;
    /* A1 */ struct TB *hash_next;
    /* A5 */ struct TB *page_next[2];
} TB;

_Static_assert(sizeof(TB) <= 128, "TB budget 128B is a memory target, not a capability");

/* A3 代码驻留. rw/rx 双映射是 M5 业务; M3 允许 rw==rx. */
/* hash = A1; page_hash = A5; pred_pool = B2; gen/flush = A3. */
typedef struct CodeCache {
    uint8_t *rw, *rx;
    size_t   cap, used;
    uint32_t gen;

    TB      *pool;
    uint32_t pool_cap, pool_used;
    PredRef *pred_pool;
    uint32_t pred_cap, pred_used;

    TB      *hash[1u << TB_HASH_BITS];       /* (pc,flags) → TB       */
    TB      *page_hash[1u << TB_HASH_BITS];  /* guest 页 → TB 链      */
} CodeCache;

/* ================= API ================= */

int   cc_init(CodeCache *cc, size_t code_cap, uint32_t tb_cap);      /* A3 */
void  cc_free(CodeCache *cc);
void  cc_flush(CodeCache *cc);                                       /* A3 */

TB   *tb_lookup(CodeCache *cc, uint64_t guest_pc, uint32_t flags);   /* A1 */
TB   *tb_translate(CodeCache *cc, uint64_t guest_pc, uint32_t flags);/* A2+A3 */
void  tb_dispatcher(CodeCache *cc, GuestState *cpu, uint64_t start_pc); /* A6 */

int   tb_chain(CodeCache *cc, TB *from, int slot, TB *to);           /* B */
void  tb_unchain(CodeCache *cc, TB *from, int slot);                 /* B3 */

void  tb_invalidate(CodeCache *cc, TB *tb);                          /* A5 (+B 若已链) */
void  tb_invalidate_page(CodeCache *cc, uint64_t guest_page);        /* A5 */

void  tb_set_span(TB *tb, uint16_t guest_size, uint16_t n_insns);    /* A2 */
void  tb_set_entries(TB *tb, uint16_t cold_off, uint16_t hot_off,
                     uint16_t host_size);                            /* A3+A4, hot=C */
int   tb_add_chain(TB *tb, uint16_t jmp_off, uint64_t guest_target); /* B1 */
void  tb_add_page(TB *tb, uint64_t guest_page);                      /* A5 */

#endif /* DBT_TB_H */
