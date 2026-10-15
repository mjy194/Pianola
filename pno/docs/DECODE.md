# Decode 设计

本文记录当前 Decode -> Lift 阶段的接口方向。示例结构是设计草案，不自动构成最终 ABI。

## `pno_dec_t`

`pno_dec_t` 是有状态的流式 decoder cursor / context，不是重量级 OO 对象。连续调用 `pno_dec_decode()` 时，它从上一条指令之后继续读取。

概念形态：

```c
typedef struct pno_dec {
    const uint8_t *p;
    const uint8_t *end;

    uint64_t ip;

    pno_dec_mode_t mode;
    uint32_t flg;
} pno_dec_t;
```

实际字段可随 Decoder 实现调整。`mode` 使用 `pno_dec_mode_t`，可取 `PNO_DEC_MODE_16`、`PNO_DEC_MODE_32` 或 `PNO_DEC_MODE_64`。至少要能表达输入范围、当前位置、当前 guest IP 和解码模式。

## 初始化

初始化只建立 Decoder 状态，不解码指令，并校验输入：

```c
bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, pno_dec_mode_t mode);
```

- 返回 `true`：成功，`d` 进入可解码状态；
- 返回 `false`：`d` 或 `buf` 为 NULL；此时 `*d` 不被修改；
- `sz == 0` 合法：随后第一次 `pno_dec_decode()` 返回 `PNO_DEC_END`。

初始化成功后可以连续解码多条指令。`pno_dec_decode()` 应推进 byte cursor 和 guest IP；需要重新开始时，由调用方重新初始化或使用明确的重置接口。

## 单条解码

核心接口方向：

```c
int pno_dec_decode(
    pno_dec_t *d,
    pno_ins_t *out);
```

- 返回 `1..15`：成功，并且值就是当前指令长度；
- 返回 `0`：一般解码失败（`PNO_DEC_ERROR`）；
- 返回负数：分类解码错误，定义见 `inc/pno/dec.h`。

因此不能直接写 `while (pno_dec_decode(...))`：负数在 C 中为真。调用方必须判断返回值是否为正数：

```c
pno_ins_t ins;
int len;

while ((len = pno_dec_decode(&dec, &ins)) > 0) {
    if (pno_lft_one(&ins, &irb))
        break;
}
```

禁止要求每条指令单独动态分配 instruction object。若结果需要跨越下一次解码调用保存，由上层显式复制到自己的存储。


## M2 当前实现（机制层）

M2 落地解码机制，指令数量服从机制需要：

```text
代码模式      PNO_DEC_MODE_16 / 32 / 64；REX 仅在 64 位模式识别
操作数宽度    一般指令：16 默认16、66=>32；32 默认32、66=>16；64 默认32、66=>16、REX.W=>64；LEAVE 在64位模式默认64、66=>16
地址宽度      16: 默认16、67=>32；32: 默认32、67=>16；64: 默认64、67=>32
ModRM 地址    16 位 BX/BP/SI/DI 组合与 disp16；32/64 位 ModRM/SIB 与 disp32
RIP 相对      仅地址宽度64的 mod=00 rm=101；地址宽度32时按绝对 disp32 处理
group /digit  80/81/83 的 ModRM.reg 字段查 grp 表选操作；FE/FF 的 Group 4/5 由 /digit 选择 INC/DEC/CALL/JMP/PUSH
立即数规则    16 位立即数；83 imm8 符号扩展；64 位 rm 目的操作数的 imm32 符号扩展；B8+r + REX.W 读 imm64
字节寄存器    无 REX 时 rm/reg 4-7 映射 AH-CH-DH-BH；有 REX 映射 SPL-R15B
```

策略边界（宁可拒绝，绝不猜错）：

- 对当前支持的编码族，`66` / `67` 按代码模式切换操作数宽度 / 地址宽度；`F2` / `F3` 前缀除 `F3 0F 1E`（CET ENDBR）外一律返回 `PNO_DEC_UNSUPPORTED`；
- 16 位和 32 位代码模式中的 `40-4F` 当前视为未支持 opcode；REX 前缀仅在 64 位代码模式识别；
- 未收录的 opcode 返回 `PNO_DEC_UNSUPPORTED`；已实现编码族中违反结构约束的编码（如 LEA `mod=11`、C6/C7 非 `/0`）返回 `PNO_DEC_INVALID`；
- `LOCK` 记录进 `pno_ins_t.lock`，不在 decode 层校验合法性；
- 段覆盖记录进 `pno_mem_t.segment`；内存实例通过 `pno_mem_t.addr_width` 保留有效地址宽度；
- 64 位模式下 `mod=00, rm=101` 始终按 IP 相对处理：默认地址宽度为 RIP 相对，`67` 前缀则为 EIP 相对，且有效地址截断到 32 位；32 位模式下同一编码是绝对 disp32；
- 立即数按操作数宽度归一化后存入 `pno_opd_t.value.imm`：16/32 位操作数零扩展为对应宽度，64 位操作数保持 64 位。`83` 组 imm8 先符号扩展再按该宽度归一化；
- REX 只在紧邻 opcode 时生效，其后出现的 legacy 前缀将其清零（SDM 规则）；
- 近分支的 rel16/rel32 按有效操作数宽度选择，rel8 不受 `66` 影响；在 64 位模式下 `66` 不影响近分支，仍为 rel32；相对目标及 decoder IP 在 16/32 位模式按代码位宽回绕；
- `REX.W` 对 Jcc rel32 当前被忽略而非报错——已知简化，后续加校验。

M2 覆盖的编码族：

```text
ALU rm,r / r,rm（01/03 行 × ADD OR ADC SBB AND SUB XOR CMP，16/32/64 位）
group1 80/81/83（rm8,imm8；rm{16,32},imm{16,32}；rm{16,32,64},imm8 符号扩展）
MOV 88/8A/89/8B/C6/C7 与 B8+r：r/m forms 支持 16/32/64 位；C7 64 位 sign-extend imm32，B8+r 按宽度读 imm16/imm32，REX.W 时读 imm64
LEA 8D（16/32/64 位目的宽度；mod=11 非法）
累加器立即数 05/2D/3D（16/32 位直接立即数，64 位 sign-extended imm32）
TEST 84/85/A8/A9/F6/F7（rm8,r8；rm,r 各宽度；AL/AX/EAX/RAX 立即数；Group 3 /0 /1 rm,imm 各宽度）
多字节 NOP 0F 1F /0（各宽度形式，正确消费 ModRM/SIB/disp 避免串位）
CET ENDBR F3 0F 1E FA/FB（ENDBR64 / ENDBR32）
LEAVE C9（16/32/64 位形式；64 位模式默认64，`66` 选择16）
MOVZX/MOVSX 0F B6/B7/BE/BF（寄存器或内存源，目标16/32/64位按编码选择）
MOVSXD 63 /r（64 位模式；默认32位源/目标，`66` 选择16位源/目标，REX.W 强制64位目标与32位源）
Group 4 FE /0,/1（INC/DEC rm8）
Group 5 FF /0,/1,/2,/4,/6（INC/DEC/CALL/JMP/PUSH 的 rm 形式，支持相应宽度）
byte ALU 00/02、08/0A、10/12、18/1A、20/22、28/2A、30/32、38/3A（rm8/r8 与 r8/rm8）
XCHG 86/87（8/16/32/64 位 ModRM 形式）
Group 2 C0-C1/D0-D3（ROL/ROR/RCL/RCR/SHL/SHR/SAR，count=1/CL/imm8）
Group 3 F6/F7（NOT/NEG/MUL/IMUL/DIV/IDIV 的 rm8/rm 形式；TEST 既有实现）
IMUL 0F AF、69、6B（两操作数与三操作数形式）
CMPXCHG 0F B0/B1、CMOVcc 0F 40-4F、SETcc 0F 90-9F
BSF/BSR 0F BC/BD
累加器立即数 04/0C/14/1C/24/2C/34/3C 与 0D/15/1D/25/35（AL imm8、16/32 位 imm{16,32}、64 位 sign-extended imm32）
PUSH immediate 68/6A（imm8 sign-extension 与 16/32/64 位 stack operand size）
短形式 XCHG 90+rd（含 REX.B；0x90 的 NOP 与 REX.B XCHG 区分）
符号扩展 accumulator 98/99（CBW/CWDE/CDQE、CWD/CDQ/CQO）
BSWAP 0F C8-CF（16/32/64 位 operand-size forms）
BT/BTS/BTR/BTC 0F A3/AB/B3/BB 与 0F BA /4-/7（寄存器与 imm8 形式）
SHLD/SHRD 0F A4/A5/AC/AD、XADD 0F C0/C1
F3 0F BC/BD（TZCNT/LZCNT），系统/trap 基础指令 0F 05/34/35/0B（SYSCALL/SYSENTER/SYSEXIT/UD2）
```

## M1 当前实现

在 M0 的 transaction cursor 和稠密 opcode map 之上，M1 扩展一组代表性编码族：

```text
固定：
    NOP
    INT3
    RET
    RET imm16

累加器立即数：
    ADD EAX, imm32
    SUB EAX, imm32
    CMP EAX, imm32

相对控制流：
    JMP rel8 / rel32
    CALL rel32
    Jcc rel8 / rel32

短寄存器编码：
    PUSH r64
    POP r64
    MOV r32, imm32
```

16 个 `Jcc` 条件码共享 `PNO_FORM_JCC_REL8` / `PNO_FORM_JCC_REL32`，实际条件码放在 `pno_ins_t.cc`；非 `Jcc` 指令将其置为 `PNO_CC_NONE`。

M1 新增的运行时编码类别：

```text
IMM16
IMM32_ACC
REG_IMM32
REG_ONLY
JCC_REL8
JCC_REL32
MAP_TWOBYTE
```

这一步不引入 ModRM / SIB；`RM` 形式由 M2 的通用 parser 覆盖（见上）。


## M0 当前实现

M0 的最小切片由 M1 包含，原始验证指令为：

```text
0x90       NOP
0xC3       RET
0xEB rel8  JMP rel8
0xE9 rel32 JMP rel32
0xE8 rel32 CALL rel32
```

所有 M1 form 仍通过静态 `pno_form_desc_t` 表描述；动态寄存器、立即数、条件码和相对目标写入 `pno_ins_t`。

单条解码使用临时 transaction cursor：

```text
成功：提交 tmp、p 和 ip
失败：out、p 和 ip 都保持不变
```

通用读取器同时检查：

- 输入剩余长度；
- 单条指令最多 15 字节；
- 小端整数读取；
- 读取失败时不提交部分状态。

opcode 表按 Intel SDM 术语命名：`pno_map_onebyte` 是一字节 opcode 表，`pno_map_twobyte` 是 `0F` 转义后的二字节 opcode 表（后续 `0F38` / `0F3A` 表将按 `pno_map_0f38` / `pno_map_0f3a` 扩展）。查找通过稠密 `[256]` 表，但表初始化不直接写 `[0x90]` 这类硬编码索引：opcode 数值只在私有 `dec_opcodes.def` 规格中定义一次，`dec_tables.c` 通过 X-macro include 生成两级 map；form 描述同样由私有 `dec_forms.def` 生成。`dec_internal.h` 只供 `src/` 内部使用，不是公共头文件。

运行时 `switch` 只分派编码类别，不为每个 opcode 写独立分支。

## 分层表示

Decode 输出分成三层：

```text
语义族 pno_op_t
    |
    v
静态 form pno_form_t -> pno_form_desc_t
    |
    v
动态实例 pno_ins_t
```

### 语义族

`pno_op_t` 只表达 `ADD`、`MOV` 等操作大类，不能单独驱动 Lift。

### 静态 form

`pno_form_t` 表达同一语义族中的稳定编码 / 语义变体，例如：

```text
RM64_R64
R64_RM64
RM64_IMM32
RAX_IMM32
```

form 描述表提供：

- 语义族；
- 操作数宽度；
- 操作数数量；
- 静态操作数角色；
- 后续可扩展的 flags、控制流和 lift handler 信息。

```c
typedef struct pno_form_desc {
    pno_op_t op;
    uint8_t width;
    uint8_t op_count;
    pno_op_role_t role[4];
} pno_form_desc_t;

const pno_form_desc_t *pno_form_info(pno_form_t form);
```

form 不把 `RM` 进一步展开为 `REG` / `MEM`。同一个 form 可以对应：

```asm
add rax, rcx
add [rbx+rsi*4+0x20], rcx
```

### 动态实例

`pno_ins_t` 只保存当前编码解析出的数据：

- 指令 IP 和长度；
- 当前 form；
- 每个操作数的实际 kind；
- 寄存器编号；
- memory 的 base、index、scale、segment、displacement；
- immediate 或 relative target 的实际数值。

动态操作数由 `pno_opd_t` 表示，使用 `kind + union`：

```c
typedef struct pno_opd {
    pno_opd_kind_t kind;
    union {
        pno_reg_t reg;
        pno_mem_t mem;
        uint64_t imm;
        uint64_t rel;
    } value;
} pno_opd_t;
```

`pno_op_role_t` 是静态 form 的角色；`pno_opd_kind_t` 是当前实例的实际形态。二者不能混用：

```text
静态 RM 角色 -> 动态 REG 或 MEM
```

`pno_form_info()` 返回静态描述；Decode 不把这些静态字段复制到每个 `pno_ins_t`。

## 字段边界

- 方向、宽度、立即数编码规则属于静态 form；
- 寄存器编号、立即数值、位移值属于动态实例；
- `pno_opd_t` 的 `kind` 只表达当前实际编码形态；
- `pno_ins_t` 不保存静态操作数角色的重复副本；
- `pno_mem_t` 当前只定义最小寻址组成，最终 ABI 仍可调整。

## `pno_ins_t`

`pno_ins_t` 是 Decode 和 Lift 之间的实例数据协议。目标是固定大小、紧凑、POD 风格、无动态分配、可复用。

当前接口形态：

```c
typedef struct pno_ins {
    uint64_t ip;
    uint8_t len;
    pno_cc_t cc;
    uint8_t lock;
    pno_dec_mode_t code_size;  /* PNO_DEC_MODE_16/32/64 */

    pno_form_t form;
    pno_opd_t opd[4];
} pno_ins_t;
```

- `code_size`：解码时的代码模式（`PNO_DEC_MODE_16/32/64`）。Lift 需要该信息推导隐式操作数宽度，如 RET/CALL 的栈宽度、PUSH/POP 在 64 位模式下的默认宽度等。
- `pno_dec_mode_t` 是 `uint8_t` typedef，保留紧凑字段布局；`PNO_DEC_MODE_16/32/64` 是支持的命名值。C 不会把该 typedef 限制为这三个值，decoder 对其他值返回 `PNO_DEC_UNSUPPORTED`。

这里的布局仍是阶段性接口，不是最终 ABI。首先验证语义和调用边界，再根据实际指令集合与基准压缩。
