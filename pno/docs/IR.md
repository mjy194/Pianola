# Lift 与 IR 设计

本文记录当前 Decode -> Lift -> IR 阶段的接口方向。IR opcode、类型系统和最终布局仍未冻结。

## Lift 边界

Lift 的职责是：

```text
pno_ins_t -> IR
```

当前不引入 stateful 的 `pno_lft_t`。优先使用直接函数接口：

```c
int pno_lft_one(
    const pno_ins_t *in,
    pno_irb_t *b);
```

实现可以先使用最简单的 dispatch 方式：

- `switch (code)`；
- `code -> function table`；
- instruction description table -> lift handler。

选择以可维护性和实测性能为依据，不为理论上的抽象收益提前增加层次。

## 首个落地切片：SSE

`pno_ir_t` 布局已定稿为固定尺寸三地址结构（`op/sub/lanes/scale/r0/r2/a/b/d/imm`，
`sub` 为 uint16 携带 guest `pno_op`——pno_op 值域超过 255，uint8 会截断），
opcode 集（`pno_irop_t`）：`GPR_READ/GPR_WRITE/VEC_READ/VEC_WRITE/LEA/
VLOAD/VSTORE/VBIN/VUN/FCMP`。`pno_irb_init` 绑定外部缓冲，逐指令零 heap。

`pno_lft_one`（src/lft.c）按 guest `pno_op` dispatch。切片一（SSE 整数）：
PADD/PSUB/PCMPEQ/PCMPGT/PMIN/PMAX/PAND/POR/PXOR/PANDN/PUNPCK 全族、
MOVDQA/U、MOVAPS/UPS、MOVAPD、MOVD/MOVQ 的 xmm<->gpr 双向、PSHUFD/PSHUFLW、
PMOVMSKB。切片二（SSE 浮点）：标量算术 ADDSS/SD、SUBSS/SD、MULSS/SD、
DIVSS/SD（VBIN 低 lane）；位运算 XORPS/PD、ANDPS/PD、ORPS/PD（lanes=128）；
比较 COMISS/SD、UCOMISS/SD 产 `FCMP`（flags 建模仍未冻结，语义挂 `sub`）；
转换 CVTSI2SS/SD（dst 读改写 merge）、CVTTSS2SI、CVTSS2SD；标量移动
MOVSS/SD（reg,reg 与 load 走 VBIN 低 lane merge 保高位，store 走 VUN
extract + VSTORE）；ROUNDSS/SD（VBIN 携带 imm8）。向量二元语义以
`VBIN.sub` 携带 guest op、`lanes` 携带元素宽度；内存操作数 lift 为
`LEA + VLOAD/VSTORE`。未覆盖的 guest 返回 0，调用方停止 block。
门禁：`pianola.lft` 测试断言每类形态的 IR 序列。

## IR domain

IR 相关公共类型和 builder 接口放在：

```text
inc/pno/ir.h
```

IR 必须独立于 Decoder，不直接依赖 Decoder 的内部结构。

`pno_ir_t` 表示一条 IR instruction。当前倾向三地址形式：

```text
%0 = ...
%1 = ...
%2 = add %0, %1
```

该形式便于后续优化、liveness analysis、register allocation 和 JIT lowering，但不代表最终 IR 已确定。

## `pno_irb_t`

`pno_irb_t` 表示当前 IR stream 的 builder state。概念形态：

```c
typedef struct pno_irb {
    pno_ir_t *buf;
    uint32_t nr;
    uint32_t cap;

    pno_irv_t tmp;
} pno_irb_t;
```

字段可根据实际 IR 实现调整。

## Builder primitive

当前只保留最基础的 builder primitive。

```c
pno_ir_t *pno_irb_emit(
    pno_irb_t *b);
```

这里的 `emit` 表示向当前 IR buffer / stream 追加一条 IR，不表示发送给 JIT。

如果最终 IR 使用显式 temporary / virtual value ID，再保留：

```c
pno_irv_t pno_irb_tmp(
    pno_irb_t *b);
```

例如：

```text
%0 = read_reg rax
%1 = read_reg rcx
%2 = add %0, %1
write_reg rax, %2
```

在 IR 表示确定前，不默认增加以下 convenience helper：

```c
pno_irb_const(...)
pno_irb_rreg(...)
pno_irb_wreg(...)
pno_irb_bin(...)
```

只有在 lifter 中出现稳定、明显、重复的模式后，才引入 helper。

## 热路径

典型路径应保持“一个可复用指令对象，解码后立即 Lift”：

```c
pno_dec_t dec;
pno_ins_t ins;
pno_irb_t irb;
int len;

if (pno_dec_init(&dec, buf, sz, ip, mode)) {
    while ((len = pno_dec_decode(&dec, &ins)) > 0) {
        if (pno_lft_one(&ins, &irb))
            break;

        /* 到达 block boundary 时停止。 */
    }
}

目标：

- 每条指令路径无 heap allocation；
- 不建立额外的 decoded-instruction list；
- 不做不必要的 instruction copy；
- Decode / Lift 语义分离，数据路径紧密。
