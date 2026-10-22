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

- 对当前支持的编码族，`66` / `67` 按代码模式切换操作数宽度 / 地址宽度；`F2` / `F3` 前缀除 `F3 0F 1E`（CET ENDBR）、`F3 0F BC/BD`（TZCNT/LZCNT）与 `F3 90`（PAUSE）外一律返回 `PNO_DEC_UNSUPPORTED`；
- 16 位和 32 位代码模式中的 `40-4F` 当前视为未支持 opcode；REX 前缀仅在 64 位代码模式识别；
- VEX（`C4`/`C5`）在 16/32/64 位代码模式均识别；16/32 位模式中 `C4`/`C5` 仅当后续字节 `>= 0xC0` 时按 VEX 处理，否则是 LES/LDS（未实现，返回 `PNO_DEC_UNSUPPORTED`）；
- VEX 之前出现 `66`/`F2`/`F3`/REX/LOCK 属于非法编码（硬件 #UD），返回 `PNO_DEC_INVALID`；`67` 与段覆盖前缀允许出现在 VEX 之前；
- VEX.R/X/B/W 为反码：仅在 64 位模式映射到寄存器扩展与 W；16/32 位模式忽略扩展位（寄存器保持 r0-r7、无 64 位宽度），VEX.vvvv 高位同样被忽略；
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
F3 0F BC/BD（TZCNT/LZCNT），系统/trap 基础指令 0F 05/34/35/0B（SYSCALL 仅64位；SYSENTER/SYSEXIT 支持16/32/64位，64位 SYSEXIT 的 REX.W 形式单独记录）
MOVBE 0F 38 F0/F1（16/32/64 位；mod=11 非法）
JCXZ 家族 E3（按有效地址宽度选择 JCXZ/JECXZ/JRCXZ；64 位模式下 `67` 选择 JECXZ）
PAUSE F3 90（`90` 仍为 NOP）
## 向量与 FPU 家族

`0F`/`0F 38`/`0F 3A` 的两字节 opcode 先按强制前缀（`NP`/`66`/`F3`/`F2`）分派到 `pno_vec_tab`；VEX/EVEX 用 `(family, map, pp, W)` 组合同样的表。命中后，`pno_form_info(form)->vec_src/vec_cls` 描述每个操作数来自哪里（ModRM.reg、ModRM.rm、vvvv、立即数、opcode、或"消费但不产生操作数"），解码器据此构造操作数，不再为每条指令写分支：

- `pno_vec_keyid[PNO_VEC_KEY_PACKED]` 把编码键压成 `pno_vec_tab` 的索引；每个 32 位表项同时保存 form 与 emitter/flags，避免再按 form 串行查询一次；
- `vec_dtab.def` 描述由 ModRM.reg/mod 选择的编码（x87 `D8`-`DF`、SSE group shift、CET `RDSSP`/`INCSPP`、`0F 01` 的 PKU/XTEST）。生成器将这些行展开为 `pno_vec_groups`：每组 8 个内存 `/digit` 槽与 64 个完整寄存器选择字节槽。运行时直接索引，不再扫描所有行；同一槽保留原规格中首先命中的行；
- x87 `FADD` / `FDIV` / `FMUL` 的 D8 与 DC 形式保留相反的 ST0/ST(i) 操作数顺序。`F3 0F 7E` 的 MOVQ 使用 XMM/m64 源 form，与 `66 REX.W 0F 6E` 的 GPR/m64 源 form 分开；
- 向量寄存器按架构槽命名（`PNO_REG_XMM0..31`）；实例的 `pno_ins_t.vec_width` 记录 128/256/512 位宽，`mask`/`zero` 记录 EVEX 写掩码与 `{z}`，`evex_b` 保留 EVEX.b（broadcast/rounding）属性；保留长度、固定位、`z+aaa=0` 编码返回 `PNO_DEC_INVALID`。
  `pno_form_desc.width == 0` 对所有 vector form 都表示“宽度由编码决定”；Lift/consumer MUST 使用实例的 `pno_ins_t.vec_width`，不得把静态宽度 0 当作有效操作数宽度。

  当前表未包含 gather/scatter/VSIB form；普通 EVEX memory operand 仍使用 GPR 的 REX.B/X 扩展（r8-r15），而 EVEX.B' 仅扩展 `mod=3` 的 vector r/m 槽。新增 VSIB form 前 MUST 单独扩展 `pno_mem_t` 与 SIB index 解码。
这些行由 `research/decoder/simd/emit.py` 从 iced 的 `InstructionDefs.txt` 生成到 `inc/pno/vec_*.def` 与 `src/vec_*.def`；x87 固定选择字节和少量编码重叠由生成器显式校正。

`dec_vec.c` 将查表、宽度和发射逻辑保留在同一个 `pno_decode_vec_core` 中；已知 family 的 legacy/VEX/EVEX 调用在本翻译单元内展开，外部通用入口仍委托同一核心。这样避免 GCC 只展开 VEX 而让 EVEX 多经一层十参数调用，同时保持标量翻译单元和编码规格不变。2026-10-20 的 EVEX 改善及未保留的复制/ABI 实验见 `research/decoder/bench/vex-optimization-2026-10-20.json`。

当前直接分派用约 30 KiB 平表和 4.8 KiB 选择表，比旧查找方式多约 19 KiB 只读数据；这是以表空间换取少一次依赖查询和消除分组扫描的取舍，后续扩表仍须用真实输入复测。

## VEX 编码 BMI1/BMI2 标量形式：ANDN、BEXTR、BLSI/BLSMSK/BLSR（NDD 目标在 VEX.vvvv）、BZHI、MULX、PDEP、PEXT、RORX（VEX.vvvv 保留为 1111b，否则非法）、SARX/SHLX/SHRX（32/64 位；map 0F38/0F3A，L 必须为 0）
```

### 融合快路径

`pno_dec_decode()` 在进入通用 parser 之前先试一条融合路径 (`pno_decode_simple`)，覆盖 64 位模式中最常见的形状：**无前缀或单个 REX、一字节 opcode map、rm/r 操作数对**，以及无操作数字节的 `NOP` / `INT3` / `RET`。

`pno_simple_tab[256]` 同时编码**资格与操作数顺序**，由 `dec_opcodes.def` 的同一组行宏生成，因此不存在“第二处”分派逻辑可供漂移：

```text
0  不合格，交给通用路径
1  rm{8,16,32,64}, r     （rm 是 opd[0]）
2  r, rm{8,16,32,64}     （寄存器是 opd[0]）
3  固定形式，无操作数字节（NOP / INT3 / RET）
```

不命中时返回 0，由通用路径重新处理；因此前缀存在（`66`/`67`/`F2`/`F3`/`F0`/段覆盖）、`0F`/VEX 转义、以及带 REX 的 `90`（短形式 XCHG / PAUSE）都走通用路径，行为与之前完全一致。

正确性约束：

- **共享而非复制**：宽度取 `pno_operand_width` / `pno_address_width`，寄存器号取 `pno_reg8` / `pno_gpr`，form 取 `pno_select_width_form`，IP 相对位移修正取 `pno_fixup_ip_rel` —— 通用路径与融合路径调用同一份实现，不存在两份必须保持一致的规则副本；
- **先校验、后写 `out`**：任何失败点（截断、越界）都发生在第一次写输出之前，所以融合路径可以直接写调用方缓冲区而无需暂存；失败时 `*out`、cursor、IP 均保持不变，返回负错误码；
- 上一条保证由测试覆盖：`truncation_rollback`（既有）与 `fused_rollback` 对每个融合形状的全部截断长度逐一验证回滚。

快路径对代码布局敏感；当前源码有显式内联边界，不能依据函数体积缩小就推断吞吐改善。2026-10-20 的对照实验中，合并入口、选择性复制及局部操作数构造改写都使部分简单路径退化，因此未保留；本轮保留了向量分派与 ModRM 分组查找的优化。测量记录见 `research/decoder/bench/optimization-2026-10-20.json`。

早期融合路径的历史测量（`perf stat -e instructions`，host instructions / guest instruction，取 5 次最小值；`base` 为关闭融合路径的同一份源码；不是本轮当前构建的性能）：

| 语料 | base | 融合后 | 加速 |
|---|---|---|---|
| ALU rm,r 重复（`short.bin`） | 268.0 | 162.0 | 1.65× |
| 单字节 NOP（`nop.bin`） | 179.0 | 113.0 | 1.58× |
| 混合形状（`mix.bin`） | 247.4 | 179.6 | 1.38× |
| libc `.text` 真实指令（363,434 条） | 304.2 | 261.5 | 1.16× |

同期 iced-x86 在同一 libc 指令集上的基线为 470.1 host instructions / guest instruction（其 `Decoder` 逐条解码 363,434 条，单位一致）。

验证手段：

- 全量差分 1,050,963 例（opcode × ModRM × 尾部字节 × 16/32/64 模式 × REX 变体，加随机流）与关闭融合路径的构建逐字段一致，零分歧；
- 4 个真实/合成语料上 `pno_ins_t` 原始字节哈希逐条一致；
- 与 iced 的 363,434 个指令边界比对：可解码指令长度**零不一致**，失败集合（25,059 条未支持指令）与优化前逐条相同。

`NOP`/`INT3`/`RET` 之所以单独列出：融合路径只处理无操作数字节的形态（带 REX 的 `90` 留在通用路径）。

这条路径的边界由测试固定；两处守卫都用**反向实验**确认过有效性（把修复回退、测试必须失败）：

- `tests/dec_test.c` 的 `fused_rollback`：去掉 ModRM 长度守卫 → 失败；
- `tests/dec_test_cases.h` 的 `64 rex.{b,w} int3/ret/nop`：把 REX 计入长度的计算改回硬编码 1 → 失败。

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
    pno_isa_ext_t isa_ext;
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
    pno_dec_mode_t code_size; /* Code bitness when decoded: 16/32/64. */

    pno_form_t form;
    pno_opd_t opd[4];
} pno_ins_t;
```

这里的布局仍是阶段性接口，不是最终 ABI。首先验证语义和调用边界，再根据实际指令集合与基准压缩。

## 向量事务提交（2026-10-20）

64 位 full 解码在 fused 路径拒绝后，允许首字节为 C4/C5/62 的向量慢路径直接写调用方的 `pno_ins_t`。选择发生在慢路径，普通整数仍使用原来的 fused 分派；其余 legacy prefix、16/32 位模式和 probe 保留事务暂存。

这个入口要求两层代码共同保证提交顺序：前缀收集、编码合法性和 ModRM 检查先完成；生成的发射器按原操作数顺序读取寻址、位移和立即数，仅保存一个必要的内存操作数临时值和立即数字节。全部读取成功后，用最终长度（包含末尾立即数）修正 RIP/EIP 相对地址，再写寄存器、内存和立即数操作数。最后提交 form、mask、zero、向量宽度等元数据。提交阶段没有可返回错误的解析。

BMI 与 SIMD 共用 VEX 前缀，但其标量解码仍可能在写部分操作数后失败，因此单独保留完整暂存，成功后才复制。它的暂存不进入普通 SIMD 发射器。cursor 和 IP 只由外层在成功时更新；任何失败仍要求调用方输出的每一个字节以及 cursor、IP 不变。

成功结果只保证头部、全部 operand kind 和当前 kind 对应的有效 payload 字段。padding、`NONE` 操作数的 payload 和未激活的 union 成员没有约定值，消费者不能对成功结果做整结构字节比较。基于这个约定，64 位 fused/general 暂存不再整块清零；成功路径必须显式定义全部有效字段。回滚检查仍对失败输出做逐字节比较。

发射器来源为 `research/decoder/simd/gen_emitters.py`，`src/vec_emitters.def` 必须重新生成，不手工修改。后续若增加可失败的操作数读取，必须放在提交阶段之前；普通标量 general 路径没有直接输出的承诺，不能仅凭它调用了共享函数而取消外层暂存。

## SSE 寄存器快路径（2026-10-20 后续）

66/CS 入口已经确认首字节是前缀，因此直接消费它并建立 `has_66`、segment，再循环处理附加前缀。首字节、后续前缀和解析完成后的 15 字节检查全部保留；首个 CS 和后续 CS 都保留在内存操作数元数据中。这样避免在循环里再次解释已知的第一个前缀。

SSE2 表仍统一决定 form 和方向。寄存器形式固定写 `opd[0]` 和 `opd[1]`，方向位只选择两个寄存器值，避免运行时计算两个操作数地址。寻址和立即数的可失败读取仍在首次输出之前完成，成功时有效字段完整，失败时输出、cursor 和 IP 不变。

## 向量内存寻址展开（2026-10-21）

`dec_read.h` 和 `dec_mem.h` 提供原有的检查读取与 ModRM/SIB 寻址实现，标量和向量共用同一份逻辑。生成发射器直接调用私有 `pno_modrm_mem`，编译器可以在向量发射器中展开寻址，减少跨文件辅助调用、参数搬运和暂存。没有强制所有寻址函数内联；在当前 Release 配置中，标量 `dec.c.o` 的 `.text` 与本轮开始时逐字节一致。

事务边界保持在发射器内：先成功读取寻址、位移和立即数，再按最终长度修正 RIP/EIP，最后写调用方输出。共享函数只处理事务内部的内存临时值，不能把它改成直接写调用方的 operand。BMI 仍使用独立完整暂存。15 字节上限与输入末尾的检查顺序沿用原实现。

这项展开使链接产物的 text/rodata 增加约 35 KiB。进一步内联 RIP/EIP 修正虽然能消除最后一次存储转发阻塞，却增加寄存器压力和字段写入，实测部分向量路径变慢，因此没有保留；发射器参数和缩放时机也沿用原设计。测量、被拒绝的实验及对照见 `research/decoder/bench/memory-optimization-2026-10-21.json`。

## 向量发射器内联预算（2026-10-21 后续）

生成器按操作数形状选择寻址入口。仅有一个向量 REG 和一个向量 RM 的两操作数形状直接使用完整共享解析器；较复杂形状使用私有 `pno_vec_modrm_mem`，把 16 位寻址交给现有 `pno_aux_modrm_mem`，32/64 位仍保留可见的共享实现。这样常见短形式不因冷调用增加暂存，较大形式又不重复展开 16 位寻址 switch。选择发生在生成时，没有新增运行时的指令种类判断。

发射器展开可见的热 helper，冷的 16 位实现隔在另一个翻译单元内，构成明确的展开边界。只选择解析器而完全依赖编译器的自动内联，会使短形式重新产生寻址调用；相应试验虽然更小，C5 和混合内存路径却变慢，因此没有保留。

常见的两种 packed REG/RM 模板在自己的入口内区分位宽：64 位展开同源 body，并把 mode 固定为 64；其余位宽进入不内联的通用处理函数。其它模板和核心分派不增加位宽判断，也没有第二张函数表。特化范围被限制在这两种形状，净体积仍小于本轮基线。

私有接口保持原来的参数类型；额外的别名提示没有带来稳定收益，且影响了 C5 的代码生成，因此已撤回。没有改变解析与提交顺序：所有可能失败的读取仍在首次调用方输出写入之前，RIP/EIP 修正仍使用包含立即数的最终长度。

本轮最终保持 `dec.c` 源码及其对象 `.text` 与起始版本一致，保护标量通用慢路径和 SSE 快路径。直接提取 VEX/EVEX 扩展位的试验本身解码正确，但使整数慢路径在两种链接布局下均变慢约 3%，已撤回。完整试验、被作废的中间构建、体积与性能门禁见 `research/decoder/bench/compact-memory-optimization-2026-10-21.json`。

## 裸向量分派与栈帧合并（2026-10-21 后续）

64 位 full 解码保留原先 fused 拒绝后的 C4/C5/62 判断，仅把该分支的调用目标换为私有 `pno_vec_decode_bare64`。不在整数入口增加分类或前置判断。新入口保留通用入口的四参数调用约定，其中 mode 由调用方保证为 64；这样标量函数的寄存器与栈布局保持不变。Release 的 `dec.c.o` text 中只有这条 call 的四个目标地址字节改变，其余 82,241 字节相同，probe 的生成指令也不变。

`dec_prefix.h` 保存原来的检查型前缀收集器，标量与向量入口共用，收集器函数正文逐字不变。第一步只把前缀收集放进小入口，仍调用已有向量分派；通用层 200 字节局部栈帧变为 56 字节。第二步通过同源的 `pno_vec_prefix_core` 在小入口内展开向量分派，前缀收集和分派合用 120 字节局部栈帧，替代原先的 200 + 88 字节，并少一次 call/return。非裸向量、16/32 位和 probe 保留原入口。

这不是全部栈空间的消除：public full 解码器的 504 字节帧不变，九参数发射器、32 字节对齐的栈参数区和内存操作数临时值也仍存在。栈帧容量本身不等于耗时；本轮用逐步 PMU 与端到端配对计时衡量调用边界合并、常量位宽折叠和寄存器搬运的共同收益，没有给出无法测得的逐函数周期占比。

检查和提交边界不变。前缀、寻址、位移、立即数和编码检查均在首次输出之前完成；BMI 仍由独立完整暂存提交。新入口只在成功后允许外层更新 cursor/IP，失败要求输出所有字节不变。生成发射器、寻址实现、RIP/EIP 最终长度修正及 C5 fused 暂存策略均未修改。

代码展开仅限已有向量分派和一个裸 64 位入口，没有新增发射器表或指令模板。链接产物 `.text` 增加 2,576 字节、`.rodata` 增加 256 字节，`.data.rel.ro` 不变。逐项测试、iced 对比、失败回滚与布局控制见 `research/decoder/bench/dispatch-optimization-2026-10-21.json`。

## 发射器参数布局与提交时机（2026-10-21 后续）

私有发射器改为六个参数：`tx, pfx, start_ip, out, modrm, info`。本轮测量的平台是 x86-64 System V，六个整数/指针参数均走寄存器，原来三个栈参数及其 32 字节对齐区消失。`info` 为 `uint64_t`，低 16 位是向量宽度，接下来的三个字节依次是 mode、family、opcode，高位不用。ModRM 保持独立参数。生成器、函数指针类型、位宽特化包装及调用方一起迁移，公开接口不变；没有新增分派表。

该布局减少访存但增加移位/掩码，不意味着所有输入的主机指令数都下降。调用方仍需保存在发射器返回后使用的状态，现有 public/裸向量/常见发射器栈帧并未一并消除。七参数控制字和单纯重排九参数的实验没有稳定收益，未保留。

只有带立即数的模板改变 RIP/EIP 修正位置：成功读完寻址、位移和立即数后，先提交操作数，再把已提交的内存值交给原来的无失败返回值修正函数。修正使用包含末尾立即数的最终长度。这样减少稀有修正调用两侧的活跃值；原来的 24 字节内存临时值和复制仍然存在。不带立即数的短模板沿用原提交安排。

首次写调用方输出之前仍已排除全部解析与编码错误。修正之后的 footer、向量头部提交均不会返回分类错误；cursor/IP 仍只由外层成功分支更新。BMI 的完整暂存、共享寻址、16/32 位语义与 C5 fused 暂存均保持原设计。失败要求输出每字节、cursor 和 IP 不变。

尝试增加热/冷解析局部值并没有消除实际转发阻塞，反而增加访存和耗时，已撤回。最终仅保留参数布局和带立即数模板的提交时机改动。正式链接 `.text` 增加 704 字节、`.rodata` 与 `.data.rel.ro` 大小不变。计数、反例、逐步测试和布局对照见 `research/decoder/bench/emitter-optimization-2026-10-21.json`。

## 内存暂存复制与转发阻塞复核（2026-10-21 后续）

本轮没有保留新的解码实现改动。带立即数的 h28 内存形式仍先保存解析结果，所有可能失败的读取成功后，再按 16 + 8 字节提交 24 字节 payload，最后无失败地修正 RIP/EIP。较窄字段存储与后续宽读取重叠，所测 VEX/EVEX 样本约有一次存储转发阻塞/条；这不是独立的复制周期占比。

九个候选分别尝试字段提交、完整头部存储、局部 64 位特化、别名提示、向量构造提交、精确宽度读取及提前读取。消除阻塞的版本增加字段访存或寄存器构造；编译器还可能重新合并小字段读取，再次产生阻塞。提前读取可以隐藏部分等待，但不同输出偏移下的整体收益不稳定。因此没有增加生产代码的向量 intrinsic、编译器屏障或新模板特化，六参数接口、共享寻址和失败回滚边界保持本轮起点的实现。源码及正式 `.text`、`.rodata`、`.data.rel.ro`、`.eh_frame` 与起点一致。

下一次改变解析中间值表示时，需要同时衡量字段构造、spill、提交访存和总吞吐；仅消除一次阻塞不足以证明优化成立。逐项补丁、测试、iced 对比、PMU 和输出地址控制见 `research/decoder/bench/copy-optimization-2026-10-21.json`。

## 紧凑寻址中间值评估（2026-10-21 后续）

对照本地 iced 1.21 源码及实际基准执行文件后，不能直接照搬其结果写入顺序：iced 的 40 字节 `Instruction` 先清空，handler 可在末尾立即数读取前写寄存器和内存字段，错误时再生成 INVALID 并推进状态；Pno 的 152 字节结果要求失败时输出每字节、cursor 和 IP 都不变。iced 普通 VEX 寻址按 ModRM 的 mod/rm 选择 24 个入口，SIB+disp8 入口一次读取 16 位并写结果；EVEX tuple 寻址走相关的另一套 helper。Pno 的逐次读取还需保持 TOO_LONG/TRUNCATED 的既有优先次序。本轮只评估中间值，不同时改读取分组、分派或公开输出格式。

三个原型仅作用于 REG/VVVV/RM/IMM 形状 h28，覆盖 VPTERNLOGD、VROUNDSD、VROUNDSS。先用 16 字节保存 disp64、base/index16、scale8，把段、地址宽度和广播元数据留到成功提交时生成；随后缩为 8 字节的 disp32、base/index8、scale8；最后尝试把这些字段合成单个 64 位值跨过最后的立即数检查。原型通过同一份 32/64 位解析正文复用寻址语义，16 位冷分支沿用原辅助入口。所有可失败读取仍先于调用方输出写入，RIP/EIP 仍按完整长度在公开的 64 位位移字段中修正。

8 字节表示的范围可行：地址寄存器为 0～17，NONE 为 255；未修正的 disp32、无符号绝对 disp16、以及该形状最大 64 倍的压缩 disp8 均可放入有符号 32 位。这个结论不意味着可压缩公开的最终地址。原型的边界输入均与基线一致，但没有稳定吞吐收益：结构体被拆为多个活跃字段，局部区减少的空间被额外保存的寄存器抵消；单字表示又增加打包/拆包指令。

因此三个原型均撤回，引擎、生成器与本轮起点逐字相同，未引入新表示、模板分支或编译器约束。保留五个经 iced probe 确认的边界回归用例。逐项代码、范围证明、PMU、iced 和配对测量见 `research/decoder/bench/address-intermediate-2026-10-21.json`。

## SIB 与 disp8 合并读取（2026-10-21 后续）

仅 h28 的 REG/VVVV/RM/IMM 形状在生成时选择 `pno_vec_modrm_mem_pair8`，覆盖 VPTERNLOGD、VROUNDSD、VROUNDSS。当 32/64 位地址使用 SIB 且 mod=1，先确认两字节都位于输入和 15 字节指令预算内，再读取一个 16 位值并一次推进 cursor。SIB 字段用已知 mod=1 的分支生成，随后直接返回，不再进入通用位移判断。16 位地址、其它位移形式、C5 模板及标量解析入口沿用原读取策略。

合并检查失败不直接决定错误类型。只返回错误的私有 helper 按原先逐次读取的顺序分类：先检查 SIB 是否超过 15 字节，再检查它是否存在；若 SIB 可用则将内部 cursor 推进一字节，再判断 disp8 是 TOO_LONG 还是 TRUNCATED。此前的合并检查已经证明两字节不能同时成功，因此该 helper 没有成功出口，也不需要输出指针或读取无法影响错误结果的字节。

例如 SIB 位于偏移 14 时，没有 SIB 字节应为 TRUNCATED；有 SIB 字节则下一字节超过长度上限，应为 TOO_LONG。不能用一次总长度错误覆盖这两个不同结果。该证明依赖调用前已拒绝完整两字节范围的私有前置条件，不能将错误 helper 用作普通读取器。

`dec_addr32_64.def` 保存原来的 checked 寻址正文，`dec_sib.def` 保存同一份 SIB 字段生成代码；默认实例与 h28 特化都引用它们。`pno_modrm_mem_init` 共享原元数据初始化。没有第二套寻址算法或额外分派表；Release 标量对象 `.text` 与起点逐字相同。尝试过的五字节合并和单一可读上限未取得足够收益，未保留。

事务提交顺序不变：寻址、位移和末尾立即数全部成功后才写调用方输出，RIP/EIP 仍使用包含立即数的最终长度，失败保持输出每字节、公开 cursor 和 IP 不变。24 字节暂存及其复制仍存在。本轮正式 `.text` 增加 272 字节，逐步测量与回滚证明见 `research/decoder/bench/read-optimization-2026-10-21.json`。


## SIB 与 disp32 合并读取（2026-10-21 后续）

沿用 h28 的 REG/VVVV/RM/IMM 形状预算，将私有入口改名为 `pno_vec_modrm_mem_sib`，同时支持原有 SIB+disp8 和已知 mod=2 的 SIB+disp32。默认标量实例通过 `PNO_SIB_PAIR8/32=0` 继续使用原读法；16 位冷寻址、C5、其它形状及 mod=0 的无基址 SIB 不扩展。共用 `dec_addr32_64.def` 与 `dec_sib.def`，不增加寻址算法或分派表。

mod=2 且 rm=4 时，先确认五字节完整位于输入和 15 字节预算内，才读取 SIB 一字节和 disp32 四字节，并一次推进 cursor 五字节；没有八字节越界读取。随后在该分支内生成共享 SIB 字段、符号扩展 disp32 并直接返回，使编译器知道这条路径有基址且无需再判断通用位移形式。原 mod=1 分支和 disp8 错误 helper 保持原策略。h28 栈帧仍为 64 字节局部区加 40 字节保存寄存器。

新的 `pno_vec_sib_disp32_error` 只在完整五字节范围已被拒绝时调用。它先判断 SIB 是否超过长度预算，再判断 SIB 是否缺失；若 SIB 存在则推进内部 cursor 一字节，再按四字节位移的长度预算分类。完整范围失败已证明该出口不可能成功，因此不需要输出指针或读取无法影响分类的 SIB 值。例如 SIB 位于偏移 11 时，缺失 SIB 是 TRUNCATED，已有 SIB 则 disp32 必然超过 15 字节，是 TOO_LONG。

所有可失败读取，包括最后立即数，仍先于调用方输出写入；失败时输出每字节、公开 cursor 和 IP 不变。24 字节暂存复制和约一次存储转发阻塞仍在。完整调度的 PMU 样本中，VEX/EVEX SIB+disp32 各少约 14 条主机指令、4 个分支；SIB+disp8 的指令和分支数不变。正式 `.text` 增加 256 字节，数据表大小不变，标量 `.text` 逐字相同。

最终独立对比的 VEX/EVEX SIB+disp32 为 14.918/17.067 ns，iced 为 11.449/13.450 ns，仍有约 30.3%/26.9% 耗时差距。正向/反向链接配对的收益分别约为 VEX 1.83%/0.68%、EVEX 3.32%/3.25%；保护路径未观察到稳定退化。RIP 立即数配对增加约 0.40%/1.34%，作为未解决的布局敏感性保留记录。逐步补丁、原始样本、反例和回滚验证见 `research/decoder/bench/disp32-optimization-2026-10-21.json`。


## RIP 立即数路径的布局复核与修正内联（2026-10-21 后续）

先比较 SIB+disp32 优化前后的固定库，再修改实现。完整调度的 RIP 样本由历史版本约 426 条主机指令变为当前起点的 425 条，分支仍为 71，load/store 仍约 70/76，转发阻塞仍约一次。没有发现新增的动态指令或访存能够解释此前 0.4～1.3% 的回退。保持向量对象指令不变，仅用诊断链接节移动 0/16/32/48 字节，同版本副本相对起点变化约 −0.60%～+0.74%，新旧版本快慢还会反转。证据支持布局敏感性，但不能将每个周期精确归因；生产代码不添加对齐填充。

本轮消除原来就存在的 RIP/EIP 修正调用开销。`dec_mem.h` 提供私有值函数 `pno_ip_rel_disp`，前置条件是调用方已经确认基址为 RIP/EIP；RIP 保留完整 64 位和，EIP 将完整和截为 32 位后零扩展。外部 `pno_fixup_ip_rel` 按原来的基址判断调用同一函数，保留其它调用者的语义。生成器仅为原 REG/VVVV/RM/IMM 形状 h28 展开已知基址的计算，其它形状保留原外部入口。既避免外部调用和保存/恢复，也避免从已提交的 payload 重新读取并分类基址。

修正仍在末尾立即数读取成功并提交内存 payload 之后，使用包含立即数的最终长度。检查读取器、SIB+disp8/disp32 分支及错误慢出口均未修改；没有提前写调用方输出。TOO_LONG/TRUNCATED 的顺序以及失败时输出每字节、公开 cursor/IP 不变的要求保持原样，24 字节暂存复制和约一次转发阻塞仍存在。

完整调度的最终 RIP 计数约为 413 条指令、68 个分支，比起点少 12 条指令、3 个分支。独立对比为 16.631 → 15.815 ns，iced 为 11.434 ns；正向/反向配对分别改善约 5.16%/6.23%，直接对比 SIB+disp32 优化前的历史库改善约 4.99%，覆盖了此前记录的回退。整数、SSE、C5 和 SIB+disp8/disp32 未见超出对照波动的退化。

先计算 64 位中间和再条件截断的原型虽然语义测试通过，却改变了标量机器码并出现整数 ALU 增加，已撤回。最终将截断保留在对应分支内，标量对象 `.text` 及公开 full/probe 指令序列恢复与起点一致。正式 `.text` 仅增加 48 字节，数据表不变，固定 frame 仍为 104 字节。逐步补丁、全部计时和布局控制见 `research/decoder/bench/rip-immediate-optimization-2026-10-21.json`。

## RIP 立即数尾部读取与直接提交（2026-10-21 后续）

仅继续特化既有 REG_VEC/VVVV_VEC/RM_VEC/IMM_IMM 形状 h28，覆盖 VPTERNLOGD、VROUNDSD、VROUNDSS。入口先把寄存器形式交给小型终端发射器，再识别 64 位模式的 mod=0/rm=5，交给 RIP/EIP 终端发射器。其余情况在原入口内展开生成的非 IP 内存正文。没有增加发射器表或改变六参数接口；非 IP 正文展开避免额外尾跳和参数搬运，编译器把它的栈帧安排在两条终端出口之后。

IP 路径先确认 disp32+imm8 五字节同时满足输入范围和 15 字节预算，再精确读取四字节位移和一字节立即数，一次推进内部 cursor。这里只用两个原始局部值跨过检查，全部成功后通过共享的寄存器、`pno_modrm_mem_init`、`pno_ip_rel_disp` 和广播元数据逻辑直接写输出。RIP 使用完整 64 位和，EIP 截为 32 位后零扩展，均包含最后立即数的长度。该发射器不再构造和复制 24 字节寻址 payload，裸 VEX/EVEX RIP 样本的整条路径转发阻塞降到接近零。带 67 的 EIP 样本仍有约 7→8 次整路阻塞，不能将局部复制消除等同于整个解码器没有阻塞；其它内存路径也仍保留原暂存和复制。

合并范围失败时仅调用错误出口：先判断四字节位移是否超过指令预算，再判断位移是否缺失；位移完整则推进内部 cursor 四字节，随后先判断立即数预算，再返回 TRUNCATED。此前拒绝完整五字节范围已经证明这条出口不能成功。例如位移完整但立即数超过第 15 字节是 TOO_LONG；同一编码缺少位移则仍先返回 TRUNCATED。没有八字节越界读取，也没有为不能影响分类的输入增加读取。

非 IP 内存正文可以省去相对地址修正：64 位模式的 mod=0/rm=5 已在入口全部分出，包括 67 前缀选择的 EIP；16/32 位模式和无基址 SIB 都是绝对寻址。SIB+disp8/disp32 的共享读取正文和错误出口未改变。该形状的形式元数据保证存在向量宽度，故私有入口只接收 128/256/512，移除不可能的零宽度后备计算；其它形状保留后备逻辑。

通用 ip/len/cc/lock/code_size 头部改由核心在发射器返回正长度后统一提交，减少 68 个发射器的重复代码，为有限的终端特化提供体积预算。所有可能失败的读取和编码检查仍先于首次调用方输出写入；头部、操作数修正和元数据提交均不再返回分类错误。失败仍要求输出所有字节、公开 cursor 和 IP 不变。

单独合并读取、提前修正、EVEX 门控和保留通用栈帧的方案均未通过性能取舍；最初的三个独立终端入口还出现小幅 SIB32/C5 波动，最终展开非 IP 正文后重新完成全部验证。没有加入生产对齐填充。逐步补丁、原始样本、保护路径与错误回滚证据见 `research/decoder/bench/rip-tail-optimization-2026-10-21.json`。

## RIP 直接分派与 EVEX 头部提交（2026-10-21 后续）

生成器从既有 REG_VEC/VVVV_VEC/RM_VEC/IMM_IMM 聚类导出私有形状标识，核心不硬编码 h28 的序号。只有编译器已知 mode=64 的调用点直接展开该形状的小型选择器和 IP 终端正文；当前是裸 64 位入口的 VEX/EVEX 分支。通用内存正文保持独立、不内联，寄存器终端仍为独立函数，避免展开完整寻址。其它位宽/通用调用点继续使用原函数表；表仍为 68 项。该形状只消耗 info 的宽度与 mode，不再为直接调用打包未使用的 family/opcode，标准六参数回调接口保持不变。

前缀核心通过 `pfx->evex` 选择 EVEX family。编译期已知 EVEX 的分支可以先读出最终 mask/zero/evex_b，再提交头部，避免默认值与最终值的重复覆盖；aaa=0 仍映射为 `PNO_MASK_NONE`（255）。family 为动态值的通用调用点保留原来的 EVEX 检查与默认值处理。没有引入头部暂存结构、向量 intrinsic 或公开结果布局变更。

全部查表、编码校验、ModRM、位移与立即数读取仍先于首次调用方输出写入。五字节范围检查、错误专用出口、SIB+disp8/disp32 读取正文和 TOO_LONG/TRUNCATED 的先后次序不变。这里只调整调用边界、编译期特化和无失败的头部提交；公开 cursor/IP 仍仅在成功时更新，失败时输出每字节和公开状态保持不变。

Release 的 bare64 帧仍为 120 B，原 IP 发射器单独的 32 B 保存区在目标路径上并入调用方，不再单独分配；public full 的 504 B 帧不变。帧数值包括保存寄存器槽、不包括返回地址，不能直接换算成耗时。完整调度的 VEX/EVEX RIP 主机指令为 368→320、404→373，load 为 59→44、67→55，store 为 67→57、75→71；转发阻塞继续接近零。数据同时包含寄存器分配和常量折叠的收益，不是单独的 call 延迟。

正式 `.text` 增加 928 B（约 0.68%），`.eh_frame` 减少 64 B，GNU size text 合计增加 864 B，数据表大小不变。曾尝试为所有向量形式预读头部、以及只展开 IP 而恢复原选择器；前者增加 C5 写入开销，后者增加调用方寄存器搬运，均未保留。完整补丁、模型边界、测试与保护路径复核见 `research/decoder/bench/rip-dispatch-optimization-2026-10-21.json`。

## 裸 VEX/EVEX 前缀收集特化（2026-10-22）

`dec_prefix_collect.def` 同一正文分别实例化通用 `pno_collect_pfx` 与
`pno_collect_bare64_pfx`。后者只由 `pno_vec_decode_bare64` 调用，要求前缀状态为空、
`tx.cur == tx.start`、首字节已经确定为 C4/C5/62。公开入口原有判断和提交点不变。
这些前提让编译器删除传统前缀循环、REX/LOCK/REP/66 冲突检查，以及最大仅五字节的
前缀内部长度预算分支；有效载荷提取和拒绝条件仍共用正文。带传统前缀及 16/32 位模式
继续使用通用实例，标量对象与 public full/probe 机器码保持一致。

裸 C4/EVEX 的反相 R/X/B 三位直接映射到 REX.R/X/B，使用一次右移和 W 合并，
不再分别移位、转换三个布尔值。C5 和通用实例保留原表达式；512 种输入位组合等价。
这项改变不减少必须执行的编码校验。独立模型中 EVEX 校验约为 11 条主机指令和
5 个分支；VEX 去掉校验反而因编译器代码生成变化变慢，因此未据此删除或推迟检查。
模型差值不等于可相加的完整解码周期。

错误顺序保持：C4 先确认第二个有效载荷字节存在，再检查 map，map 拒绝先于缺失
opcode；EVEX 先确认剩余三个前缀字节与 opcode 都可读，再检查固定保留位、map、
LL 和零掩码。通用前缀的 TOO_LONG/TRUNCATED 优先级不变。输出仍只在全部可能
失败的读取和校验完成后写入，公开 cursor/IP 只在成功后提交。

体积没有增加：同一独立执行文件 `.text` 减少 704 B，`.rodata` 减少 256 B，
展开信息增加 8 B，GNU size text 合计减少 952 B。没有新增运行表或生产对齐填充，
裸入口栈分配仍为 120 B。非 IP 内存路径仍有 24 B 暂存；本轮未改变该寻址算法。
完整数据及候选源快照见 `research/decoder/bench/rip-prefix-optimization-2026-10-22.json`。

## SIB 尾部读取后直接生成结果（2026-10-22）

四操作数 REG_VEC/VVVV_VEC/RM_VEC/IMM_IMM 形状的生成器继续导出原有聚类身份，
为 h28（VPTERNLOGD、VROUNDSS、VROUNDSD）增加私有 SIB 发射入口。
该入口只处理 `rm=4`、`mod=1/2`、32/64 位寻址：先沿用 SIB+disp8/disp32 的 checked
成对读取，再检查立即数；跨越最后的失败点时仅保留原始 SIB、符号位移和立即数字节。
成功后复用 `dec_sib.def`、内存初始化/压缩位移和寄存器规则直接写结果，避免提前构造
24 字节内存 payload 及其 16+8 字节复制。公共结构和失败回滚契约不变。

最终保留原形状选择器的寄存器/IP 优先次序与原内存回退正文，只在新的私有包装入口
先判断 ModRM，再计算模式和地址宽度。mod=0、非 SIB 可以直接回退，避免重复的模式
计算；16 位寻址仍去原回退。动态合并尾部读取、前缀字段快照、收缩回退及更改选择器
分支的原型没有保留，具体吞吐与布局取舍见测试记录。

所有分类失败和输入读取均先于第一条输出存储。原 SIB-before-displacement 的错误出口、
TOO_LONG/TRUNCATED 顺序、私有游标推进、`has_mem` 标记与公开 cursor/IP 成功提交点
保持。发射表仍为 68 项，无新运行表、公开入口分支或生产对齐填充。

目标 SIB 成功正文的栈口径为 48 B 保存寄存器区，原内存入口为 104 B，不含返回地址；
不能用差值直接推算帧延迟。整路转发阻塞由约一次降到接近零，但可能退休更多指令/存储。
最终 `.text` 增加 848 B（约 0.62%），常量数据不变；其它形状、mod=0 和 probe 的所有
暂存尚未全部消除。完整实验见 `research/decoder/bench/sib-direct-optimization-2026-10-22.json`。

## 混合流的已知模式 SIB 正文与冷出口（2026-10-22）

h28 SIB mod1/2 入口限定为 64 位解码模式（包括 67 地址宽度覆盖），其它解码模式
沿用原共享内存解析器。正文按已知模式生成 vvvv 等字段。原成对 SIB/disp8 或 SIB/disp32
读取及随后立即数检查全部成功后，先写立即数，再生成寄存器和内存字段，缩短原始值存活范围。
仅在两个只返回错误的 SIB 读取出口增加 cold 属性，让 GCC 分离错误正文及调用方的
少量失败片段。没有生产填充、人工对齐、新运行表或公开入口分支。

错误优先级、私有游标/has_mem、失败全部输出回滚和公开提交点保持；成功正文保存区
48→32 B，不含返回地址。仅模式专门化和未分冷区的先写立即数版本分别仍有混合或 RIP
布局回退，所以没有用最少指令或最小帧单独决定取舍。最终本机 `.text` 减少 208 B，
增加的展开信息后 GNU text 仍少 136 B。所有原型、产物绑定和量化见
`research/decoder/bench/mixed-layout-optimization-2026-10-22.json` 与 TESTING.md 的续轮。

## SIB 结果提交的别名边界（2026-10-22）

h28 SIB 入口将原始字节读取和结果提交分成两个 always-inline 函数。SIB/位移和
立即数的所有 checked 读取成功后，才进入 `pno_vec_commit_sib_imm`；它只访问互不重叠
的私有事务、私有前缀和调用方结果，并在这个边界提供 `PNO_RESTRICT` 信息。
没有新增实际调用或参数栈搬运，也没有改变公开 API 的别名契约。

这使编译器消掉内存初始化时重复的 `has_mem` 写入；读取前的原始标记保留，所以
错误顺序、失败时的内部状态和公开回滚行为都沿用原实现。SIB 映射、EVEX 压缩位移、
广播、立即数优先提交及 16/32 位模式回退继续共用原规则。

本机构建的整路指令少约 2 条、写入少 1 次，保存区仍为 32 B；SIB 函数正文多 8 B，
占用原有编译器对齐空间，整个 `.text` 和数据表大小不变。其它函数的代码字节和地址
不变。未采用会扩大影响范围的位移单次写入原型，完整取舍和复核见
`research/decoder/bench/sib-commit-optimization-2026-10-22.json`。

## 已知前缀族的头部提交与形状准备（2026-10-22）

`pno_decode_vec_core` 的已知 VEX 调用方跳过发射后的 EVEX 标志重读。已验证的
VEX/EVEX 前缀会在进入分派前拒绝 LOCK，因此这两个已知族提交 `lock=0`，让编译器
合并相邻的 lock/code_size 写入。动态族和传统前缀保留原字段行为，头部始终在
发射器返回正长度之后提交。

64 位模式下，生成器确定的 REG_VEC/VVVV_VEC/RM_VEC/IMM_IMM 形状在 VEX 非 0F
map 和 EVEX 中提前准备必有的 ModRM 与向量宽度，跳过通用操作数存在位/VZERO
宽度分支。宽度仍用 `pno_vec_width`，包括 fixed-128 标志；VZERO 编码验证保持。
VEX 0F/C5 使用通用准备和原发射表，不复制第二段直接立即数正文；未走提前准备的
形状仍通过同一发射表支持。元数据契约检查遍历该形状的全部三条 form。

前缀解析、查表、checked reader、寻址和公开提交点保持；TOO_LONG/TRUNCATED
顺序、操作数失败输出回滚不变。标量对象和 public full/probe 规范化反汇编保持；
旧 0F helper 在符号化重定位后指令相同，但地址会变化。SIB 和共享内存发射器的
代码字节及地址不变。通用入口有代码生成变化，没有声称其机器码也不变。

裸入口仍分配 120 B、SIB 保存区仍为 32 B。最终 `.text` 增加 448 B（约 0.32%），
展开信息增加 88 B，表大小不变。原小体积方案的 C5 寄存器偏移回退复现约 2%，
已撤回；最终用有限代码增量保留 C5 准备路线，并按正反向/逐偏移保护结果验收。
完整数据见 `research/decoder/bench/entry-dispatch-optimization-2026-10-22.json`。


## 公共入口分派/前缀复测（2026-10-22 续轮）

本轮交付保持上一轮 `delivery` 的全部生产代码；没有保留未通过保护流门禁的原型。
公共入口在四组 VEX/EVEX SIB 流中仍约占整路周期的 54–55%。按内联源位置归类，
前缀解析/校验约占整路 15–20%，分派、ModRM/宽度准备和调用合计约占 21–33%，
头部提交约占 2–5%。这些是带采样偏移的工作位置占比，不是可直接相加消除的独立成本。

两级 baked-keyid → dispatch 表仍保留。预缩放行索引、提前构造 key、共享已读首字节、
分离 C5 入口等原型各有局部收益，但保护流中出现回退。另一个原型将 VEX/EVEX 的
23 KiB 密集行换成 10 KiB 无碰撞标签表；全部 165 个有效键/操作码（含 WIG 别名）
和完整键域等价检查通过，但散列、标签校验增加指令与分支，吞吐未达到门禁，因此撤回。
100% scheduled 的事件子集显示：VEX SIB 整路多 9 条指令、2 个分支、2 次读和 1 次写；
EVEX SIB 少 1 次读，但多 5 条指令和 1 个分支。两者保存区仍为 120 B。
它的生成器、元数据布局和专用测试同样未进入当前生产版本。

最终生产源与本轮起点逐文件相同；独立基准和三种对照布局的五个运行时节均与基线相同。
裸入口仍分配 120 B，SIB 保存区仍为 32 B；没有代码、只读表或展开信息增量。
错误顺序、事务回滚和成功提交规则沿用上一轮。逐项原型、未筛掉的原始异常值、
测试/iced 对比及复现源码见 `research/decoder/bench/entry-prefix-optimization-2026-10-22.json`。

## 对照 iced 的字段表示与成功提交实验（2026-10-22）

本轮没有保留生产优化。实际计时依赖是 registry 的 iced-x86 1.21.0，
与仓库中的 iced 源文件并非逐字节相同；报告记录了实际源码与哈希。
对每个样本的第一条合法指令逐机器指令跟踪，排除基准循环，得到：

| 路径 | PNO 整路 / 入口至头部 | iced 整路 / 入口至头部 |
| --- | ---: | ---: |
| VEX SIB+disp8 | 337 / 224 | 242 / 174 |
| EVEX SIB+disp8 | 390 / 265 | 313 / 218 |
| VEX SIB+disp32 | 338 / 224 | 246 / 174 |
| EVEX SIB+disp32 | 386 / 265 | 313 / 218 |
| C5 内存 | 343 / 218 | 208 / 159 |

“入口至头部”包括前缀、分派和成功头部写回，排除独立操作数/寻址函数；
这是代表样本的动态指令数，不是周期占比或整个语料均值。RIP 的操作数生成内联在
入口内，因此不套用这个拆分。iced 公共函数本身执行约 80 条，PNO 对应 VEX/EVEX
为 71/84 条；不能把全部差距归因于公共入口。SIB 约一半指令差距来自后续操作数构造。

iced 同样展开 vvvv、向量长度和寄存器扩展位，但部分 W/B 标志保留在编码位附近，
寄存器扩展量直接接近编号的 8/16 单位。其 VEX/EVEX 合并 reader、类型化 handler
减少部分读取及形状准备；仍存在 mandatory/W/length 转发和多次表访问。
其 40 B Instruction 允许提前初始化/写入，非法编码会重置结果并推进游标。
PNO 的 152 B 结果要求失败时全部字节及公开游标/IP 不变，因此不能照搬提前写公共结果。
输入界限与 15 B 上限合并判断也不能直接替换本实现的 TOO_LONG/TRUNCATED 顺序。

依次测试 raw P2 压缩、延后 mask/zero 展开、独立成功头部提交、两字节输出形状合并，
以及保留 EVEX P0 扩展位。局部最多减少 EVEX SIB 7 条、EVEX RIP 11 条机器指令，
但或增加 VEX 参数保存/恢复，或出现可复现的 C5/整数/SSE 回退。两字节合并版本的
C5 存储曾在一次长测中持平，第二次长测在输出缓冲区偏移 8/32 字节时又慢 1.68%/1.51%；没有丢弃该异常。
偏移相对于 64 字节对齐的输出存储起点，输入字节缓冲区未作偏移。
全部撤回，生产源码、运行时节、错误顺序和提交点保持本轮基线。
完整试验与源码见 `research/decoder/bench/iced-prefix-optimization-2026-10-22.json`。
