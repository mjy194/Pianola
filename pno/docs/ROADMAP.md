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

bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, pno_dec_mode_t mode);

int pno_dec_decode(pno_dec_t *d, pno_ins_t *out);
```

Decoder 支持 `PNO_DEC_MODE_16`、`PNO_DEC_MODE_32` 与 `PNO_DEC_MODE_64`。`66/67` 按代码模式切换操作数 / 地址宽度；16 位地址使用 BX/BP/SI/DI 组合，32/64 位地址使用 ModRM/SIB；只有有效地址宽度为 64 时 `mod=00, r/m=101` 才是 RIP-relative。内存结果保留 `addr_width`；16/32 位代码 IP 与相对目标按 bitness 回绕。REX 仅在 64 位模式识别。
现有整数指令族现支持对应的 16/32/64 位形式：ALU rm,r / r,rm、byte ALU、group1 80/81/83、Group 2 shifts/rotates、Group 3 NOT/NEG/MUL/IMUL/DIV/IDIV、TEST、MOV、LEA、XCHG（ModRM 与 accumulator-short）、CMPXCHG、IMUL 两/三操作数、CMOVcc、SETcc、BSF/BSR、BSWAP、PUSH immediate、accumulator immediate、CBW/CWDE/CDQE、CWD/CDQ/CQO、BT/BTS/BTR/BTC、SHLD/SHRD、XADD、TZCNT/LZCNT、SYSCALL/SYSENTER/SYSEXIT/UD2、多字节 NOP、CET ENDBR、LEAVE、MOVZX/MOVSX/MOVSXD、MOVBE、JCXZ/JECXZ/JRCXZ、PAUSE、VEX 编码的 BMI1/BMI2 标量形式，以及模式相关 PUSH/POP 和近分支。

向量/FPU 家族（`dec_vec.def` 驱动的表解码）：legacy `0F`/`0F 38`/`0F 3A` 的 SSE/SSE2/SSE3/SSSE3/SSE4/MMX 形式与 `66`/`F2`/`F3` 强制前缀，VEX 2/3 字节的 AVX/AVX2 形式，EVEX 的 AVX-512 形式（`k1-k7` 写掩码、`{z}`、`L'L` 128/256/512、`R'`/`V'` 扩展寄存器），x87（`D8`-`DF` 的 `/digit` 与 `ST(i)` 形式），字符串指令，以及 `0F 01`/`0F AE`/`F3 0F 1E` 的系统与 CET 形式。

尚未实现：`/usr/lib/libc.so.6` `.text` 样本已 0 条 `PNO_DEC_UNSUPPORTED`；未覆盖的编码空间（其余 SSE/AVX/AVX-512 opcode、XOP、MVEX、其余系统指令）在表里没有行，因此仍然明确返回 `UNSUPPORTED`。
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
