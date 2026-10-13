# 当前状态与后续范围

## 当前 baseline

当前 Decode baseline 采用三层表示：

```c
typedef enum pno_op pno_op_t;
typedef uint16_t pno_form_t;
typedef struct pno_form_desc pno_form_desc_t;
typedef struct pno_opd pno_opd_t;
typedef struct pno_ins pno_ins_t;
```

```c
const pno_form_desc_t *pno_form_info(pno_form_t form);

bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, uint32_t mode);

int pno_dec_decode(pno_dec_t *d, pno_ins_t *out);
```

`pno_dec_decode()` 返回有符号整数：`1..15` 是成功解码的指令长度，`0` 是一般失败，负数是分类解码错误；当前错误码定义在 `inc/pno/dec.h`。M2 已落地机制层：前缀收集（含 REX，紧邻 opcode 才生效）、REX.W 宽度选择、ModRM/SIB/disp8/disp32、RIP 相对（disp 修正为绝对目标）、group `/digit` 分派、imm8 符号扩展与 imm64 读取、字节寄存器 AH/SPL 映射；`66/67/F2/F3` 一律 `PNO_DEC_UNSUPPORTED`。指令覆盖：M1 全集 + ALU rm,r/r,rm（8 op × 32/64 位）+ group1 80/81/83 + MOV 88/8A/89/8B/C6/C7/B8（含 imm64）+ LEA + 累加器 REX.W simm32。仍未实现：16/32 位操作数宽度、32 位寻址、0F38/0F3A、VEX/EVEX、FPU/SIMD。
```c
/* inc/pno/ir.h */

typedef struct pno_ir  pno_ir_t;
typedef struct pno_irb pno_irb_t;

pno_ir_t *pno_irb_emit(
    pno_irb_t *b);

/* 仅当 IR 使用显式 value ID 时需要。 */
pno_irv_t pno_irb_tmp(
    pno_irb_t *b);
```

```c
/* inc/pno/lft.h */

#include <pno/dec.h>
#include <pno/ir.h>

int pno_lft_one(
    const pno_ins_t *in,
    pno_irb_t *b);
```

这些是当前 baseline，不意味着内部表示或 ABI 已经冻结。

## 尚未锁定

以下内容需要在进入对应实现阶段后再定：

- `pno_ins_t` 中 memory operand 的最终表示；
- `base + index * scale + displacement + segment` 的编码方式；
- `pno_form_t` 的完整 enum 和生成策略；
- `pno_form_desc_t` 的最终字段布局；
- 完整 IR opcode 集和 type system；
- IR value 的最终表示；
- FLAGS / condition code 的建模方式；
- load/store IR 的最终形式；
- guest register model；
- block boundary 规则。

## 暂不进入当前阶段

除非任务明确要求，不提前设计：

- Translation Block（TB）数据结构；
- JIT backend；
- execution loop；
- code cache；
- guest memory / soft-MMU；
- Tracing / TTD。

## 修改约束

修改 Decode / Lift 架构时：

1. 保持公共头文件单向依赖。
2. 保持 `pno_ins_t` 紧凑、可复用。
3. 避免 per-instruction heap allocation。
4. 不让 Decoder 内部细节泄漏到 IR。
5. 不让 IR 内部细节反向污染 Decoder。
6. 使用 `code` 作为 Decode -> Lift 的主要 dispatch key。
7. 静态语义优先通过静态表表达。
8. 没有明确 state / lifetime 需求时，不创建额外对象。
9. 不因理论性能担忧提前合并 Decode 与 Lift，先做基准。
10. 优先简单、直接的 C 数据结构。

当某个未决部分真正进入设计阶段时，更新对应专题文档；只有稳定的跨任务规则才进入 `AGENTS.md`。
