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
- `LOCK`（`0xF0`）在 decode 层依据静态只读表 `pno_form_lockable` 与目标操作数类型执行统一合法性校验（Intel SDM Vol. 2A 规范）：仅允许修饰标量 RMW 指令族（`ADD`/`ADC`/`AND`/`BTC`/`BTR`/`BTS`/`CMPXCHG`/`DEC`/`INC`/`NEG`/`NOT`/`OR`/`SBB`/`SUB`/`XOR`/`XADD`/`XCHG`）且第 0 操作数为内存（`PNO_OPD_MEM`）的编码，合法时记录进 `pno_ins_t.lock`；其余非法编码（含寄存器目标 RMW、非 RMW 标量、x87/串操作与向量指令）在全部字节读取完成后返回 `PNO_DEC_INVALID`（保持 `PNO_DEC_TRUNCATED`/`PNO_DEC_TOO_LONG` 优先级与事务回滚不变）；
- 段覆盖记录进 `pno_mem_t.segment`；内存实例通过 `pno_mem_t.addr_width` 保留有效地址宽度；
- 64 位模式下 `mod=00, rm=101` 始终按 IP 相对处理：默认地址宽度为 RIP 相对，`67` 前缀则为 EIP 相对，且有效地址截断到 32 位；32 位模式下同一编码是绝对 disp32；
- 立即数按操作数宽度归一化后存入 `pno_ins_t.imm`（双立即数指令的第二个立即数存入 `imm2`，统一通过 `pno_ins_opd_imm()` 读取）：16/32 位操作数零扩展为对应宽度，64 位操作数保持 64 位。`83` 组 imm8 先符号扩展再按该宽度归一化；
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
- 向量寄存器按架构槽命名（`PNO_REG_XMM0..31`）；实例的 `pno_ins_t.vec_width` 记录 128/256/512 位宽，融合快速路径与 general 路径必须给出相同的 `vec_width`（legacy SSE 形式一律 128，VZEROALL 为 256），`mask`/`zero` 记录 EVEX 写掩码与 `{z}`，`evex_b` 保留 EVEX.b（broadcast/rounding）属性；保留长度、固定位、`z+aaa=0` 编码返回 `PNO_DEC_INVALID`。
  `pno_form_desc.width == 0` 的 vector form 使用编码向量宽度；混合 GPR/向量 form 可用静态 width 记录 GPR 位宽。Lift/consumer MUST 结合 form 与实例 `vec_width` 解释各操作数，不能把静态 width=0 当作有效数据宽度，也不能将 `vec_width` 一律赋给所有操作数。例如 VCVTPD2PS 的 `vec_width` 表示源/编码宽度，而目标始终 XMM（128 位）；VEXTRACTPS 的静态 width 记录 GPR 位宽，内存目标始终 m32。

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

动态操作数以扁平单缓存行布局保存在 `pno_ins_t`（56 字节，8 字节对齐）中，通过 `pno/dec.h` 提供的内联访问器（`pno_ins_opd_kind`、`pno_ins_opd_reg`、`pno_ins_opd_imm`、`pno_ins_opd_rel`、`pno_ins_mem` 及分字段访问器）读取：

`pno_op_role_t` 是静态 form 的角色；`pno_opd_kind_t` 是当前实例的实际形态。二者不能混用：

```text
静态 RM 角色 -> 动态 REG 或 MEM
```

`pno_form_info()` 返回静态描述；Decode 不把这些静态字段复制到每个 `pno_ins_t`。

## 字段边界

- 方向、宽度、立即数编码规则属于静态 form；
- 寄存器编号、立即数值、位移值属于动态实例；
- `pno_ins_t.opd_kind[i]` 只表达当前实际编码形态；
- `pno_ins_t` 不保存静态操作数角色的重复副本；
- `pno_mem_t` 用于解包后的内存寻址值视图，实例内部将 `addr_width`/`scale`/`element_width`/`broadcast` 压缩在单字节 `mem_flags` 中。

## `pno_ins_t`

`pno_ins_t` 是 Decode 和 Lift 之间的实例数据协议。目标是固定大小、紧凑、单缓存行（56 字节、8 字节对齐）、POD 风格、无动态分配、可复用。前 19 字节与 `pno_view_t` 完全一致。

当前接口形态：

```c
typedef struct pno_ins {
    uint64_t ip;
    uint8_t len;
    pno_cc_t cc;
    uint8_t lock;
    pno_dec_mode_t code_size;
    pno_form_t form;
    uint8_t mask;
    uint8_t zero;
    uint16_t vec_width;
    uint8_t evex_b;

    uint8_t opd_kind[4];
    uint8_t mem_flags;
    pno_reg_t reg[4];
    pno_reg_t mem_base;
    pno_reg_t mem_index;
    pno_reg_t mem_segment;
    uint16_t imm2;
    int64_t mem_disp;
    uint64_t imm;
} pno_ins_t;
```

消费者应通过 `pno/dec.h` 的 `static inline` 访问器读取操作数，避免直接依赖 `mem_flags` 位域编码或双立即数字段布局。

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

## 分派与形状宽度准备复核（2026-10-22）

本轮没有保留生产优化。对照实际 registry iced-x86 1.21.0 的 typed handler，
其寄存器基值、code 和 EVEX tuple 策略已在 handler 数据中确定；PNO 还要从
form 取得 emitter flags 并计算向量宽度。iced 同样有 mandatory/W/length 转发，
不能把整段分派视为可删除开销。代表指令的 key+lookup 为 VEX 22 条、EVEX 18 条；
宽度准备为 VEX/EVEX/C5 10/11/12 条机器指令。这是首条合法 fixture 的内联源码
归因计数，不是周期占比，也不表示错误分类检查可以移除。

复核的候选在生成器确认立即数形状的宽度策略一致后，仅向 EVEX 快路径提供静态
width flags；未来混合形状仍退回运行时 flags。没有新增表或发射器参数，错误检查
顺序与输出提交边界不动。EVEX SIB/RIP 各少 1 条指令，text 少 16 B，入口保存区
仍为 120 B。VEX/C5 代表路径指令数不变，但共享入口的代码布局仍会变化。

收益不足以覆盖保护流风险：EVEX SIB+disp8 长测两布局分别约快 0.02%/0.46%，
整数/SSE/向量内存混合流在输出缓冲区偏移 0 的四次短/长、正/反布局检查均慢
0.33–0.71%。因此撤回候选，最终生产源码和五个运行时节与基线相同。偏移相对于
64 字节对齐的输出存储，输入字节缓冲区未偏移。完整原始值、对照波动、候选补丁
和恢复后重建的证据见 `research/decoder/bench/shape-preparation-optimization-2026-10-22.json`。


### BMI 与慢整数诊断（2026-10-22，23 日完成复核）

三个优化候选均未通过性能保护，生产解码实现恢复基线。BMI 候选先完成所有
可能失败的解析（包括 RORX 末尾立即数），再直接写结果，省掉 152 字节暂存
初始化和复制。ANDN 执行路径访问数从 407 降至 365，BMI 桥接从 86 降至 44，
吞吐计时改善约 25%；但 RIP 立即数的长测小幅回退重复出现，因此未保留。
通用整数操作数去清零候选同样因保护路径回退撤回。

上述是候选测量，不是最终收益；指令访问数也不是周期占比。保留三个 RORX
回滚测试和完整诊断报告，见 `research/decoder/bench/bmi-slow-optimization-2026-10-22.json`。
最终错误顺序、失败回滚、指令和数据布局与基线实现一致。


### 慢整数重复分派诊断（2026-10-23）

SHLD/XADD 的快速核心在拒绝前各有 44 次指令访问（包含公共入口则为 127），
LOCK ADD 为 15（公共入口 94）。回退重置 cursor 后，前缀收集分别为 26/26/48，
宽度准备各 12。后两项包含必要状态构造，不应全部视为可删除的重复工作。
重复的是首字节/前缀分类、0F 特例尝试以及随后单字节表到双字节表的分派。

实验比较裸 0F 跳过收集、裸 0F 直接进入双字节主体、在原收集 switch 增加 0F
终止项。均通过正确性检查，但目标混合流未改善，LOCK ADD 回退或代码增长明显，
三版全部撤回。最终解码源码和运行时节保持基线；没有修改公共 API 或增加状态
传递字段。指令访问数不是周期占比，减少访问数不等于减少整体耗时。


### LOCK ADD 调度依赖诊断（2026-10-23）

后续硬件计数及固定大小的指令交换实验定位了分派候选的主要回退来源：
通用解码把操作数暂存的 disp 写入（该 LOCK ADD 样本为 0）排在第一次 16 字节
读取之后，改变了随后复制的依赖链。只交换这两个互不依赖的指令，其他字节及
函数地址不变，指令/读写数量相同，周期从约 103 降至 91；另一组为 105→89。
因此退休指令数量、栈帧大小、存储转发阻塞次数都不能单独代表耗时。

尝试直接写入已有事务缓冲区、统一寄存器写入、局部编译器物化约束。它们均
通过正确性检查，但普通整数/SSE 性能保护未通过，全部撤回。最终源码和五个
运行时节与基线一致；诊断二进制补丁、NOP 及空汇编约束均未进入生产。
详见 `research/decoder/bench/lock-stalls-optimization-2026-10-23.json`。


### 2026-10-23: public-entry layout isolation experiment

The measured slow-section and public-hot-section candidates were rejected; the
production decoder remains unchanged. Moving the general fallback out of the
public entry's input section keeps decode/probe addresses fixed while changing
its operand construction, but the initial relocation itself regresses ordinary
integer and SSE paths. It also leaves later vector code movable. Identical
normalized public instructions support a placement explanation, not an increase
in fast-path decoding work; no particular cache/front-end mechanism is established.

Direct construction in the existing caller-owned transaction buffer retains the
experimental LOCK ADD benefit (about23–26% in paired comparisons), but still fails
the original-baseline protection gate. The public output is committed only after
success; none of these experiments changes error-order or rollback semantics.
No section attributes, padding or operand-construction changes are retained.
See the benchmark README's public-entry isolation section and
`research/decoder/bench/entry-isolation-optimization-2026-10-23.json` for both
original-baseline and isolated-baseline comparisons and exact coverage.


### 2026-10-23: complete fallback isolation and SSE fusion

Diagnostic relocation separates the public-entry/helper text group from vector
text. SSE's adverse entry layout loses one macro-fused compare/jump per decode;
relocating only vector text does not recover it. Retired instruction and memory
access counts remain unchanged. A first-instruction trace identifies a boundary-
crossing pair at decode+0x55ac as a plausible contributor, without proving unique
per-instruction cycle attribution.

An executable `.pno_decode_slow` section after ordinary/vector text, plus 32-byte
public-entry alignment, restores the fusion count under the tested GCC/ELF build.
With that layout, adding direct operand construction in the existing private
transaction buffer leaves the complete ordinary/vector `.text` byte-identical.
However SHLD regresses in paired timing and standalone PMU; 64-byte entry alignment
also regresses ordinary integer/SSE in one link order. All candidates are rejected
or superseded and production remains unchanged. No section or alignment attributes
are retained. See the benchmark README and
`research/decoder/bench/full-isolation-optimization-2026-10-23.json` for limits,
coverage and the unretained LOCK ADD gains.


### 2026-10-23：libm 标量浮点与 FMA 覆盖

新增的 25 个 form 继续使用静态表分派，FMA3 复用原有三操作数发射器。
FMA3 的 W1、FMA4 的 W0/W1 使用独立的精确 W 表，不能直接修改与 WIG
共用的表；否则可能把单精度编码识别成具有相同操作数形状的双精度指令。

`PNO_SRC_IS4` 表示末尾字节高四位给出的寄存器。FMA4 W1 的第四操作数
来自 ModRM，而第三操作数来自 /is4；发射器按物理编码顺序先解析内存，
再读取 /is4，最后写出全部操作数。RIP/EIP 以包含 /is4 的最终长度修正。
低四位忽略，非 64 位模式按 iced 的规则保留寄存器编号低三位。
新增 `PNO_ISA_FMA`、`PNO_ISA_FMA4` 元数据枚举；它们描述 CPUID 类别，
不代表运行时 CPU 特性检查，也不增加 Lift 实现。

新增的 VMOVSD 内存加载采用直接 opcode 分派，ModRM 统一由受检读取器读取；
寄存器兄弟形式仍返回 UNSUPPORTED。避免分组预读在第 15 字节处先返回
TRUNCATED，保留 TOO_LONG 的优先级。VMOVSD 和 VCOMISD 在对应发射器中校验保留 vvvv，
所有可能失败的读取和校验仍先于输出写入。`TOO_LONG` 优先于对应读取的
`TRUNCATED`；失败时输出全字节、cursor 和 IP 不变。

新增的四个发射器放在 `dec_vec_ext.c` / `.pno_decode_ext`，共享
`dec_vec_shared.h` 和原来的内存解析器。只分离 ELF section 仍会影响编译器
对旧函数的排列，独立编译单元才恢复了旧 `dec_vec.c.o` 的 `.text` 字节一致性。
生成器同时核对 descriptor 和 packed emitter 的 fixed-128 元数据，防止漂移。

### 2026-10-23：libm 第二批高频覆盖

增加 `VXORPD`（VEX XMM/YMM，寄存器/内存）、`FSUB ST(0),ST(i)` /
`FSUB ST(i),ST(0)`、`FDIVRP ST(i),ST(0)`，新增三个 form 和操作枚举。
`VXORPD` 复用既有三操作数发射器；生成器将 FSUB 的 D8/DC 操作数顺序
映射到 FADD 的发射模板，将 FDIVRP 映射到 FDIVP 模板。描述表仍保留各自
独立操作语义，不改变 Decode → Lift 的操作标识，也不增加 Lift 实现。
发射器数仍为 72；公共入口、受检读取和结果写回逻辑均不变。

### 2026-10-23：MXCSR、FSQRT 与 VUCOMISD

新增四个 form / 操作枚举：VEX `VSTMXCSR m32`、`VLDMXCSR m32`、
`VUCOMISD xmm,xmm/m64` 和 x87 `FSQRT`，仅扩展 Decode。
MXCSR 两个方向共用一个独立扩展发射器，在寻址前检查保留 vvvv 和 L=0，
W 忽略；FSQRT 复用无显式操作数模板；VUCOMISD 复用 VCOMISD 的校验与
构造模板，固定向量宽度 128，W/L 忽略，仍保留独立操作标识。

MXCSR 使用已有 ModRM 分组查表：选择字节缺失时先返回 TRUNCATED；
选择成功后，受检 ModRM/SIB/位移读取保持 TOO_LONG 优先于 TRUNCATED。
本轮未更改公共分组查表的既有顺序。VUCOMISD 使用直接 opcode 分派，
第 15 字节处缺少 ModRM 时返回 TOO_LONG。上述差别由专门边界用例锁定。
保留位检查及全部可能失败的读取仍在输出写入之前，失败完整回滚。

### 2026-10-23：比较、混合选择与高频转换

新增 VCMPSD、VBLENDVPD、ANDNPD、VCVTTSD2SI、CVTTSD2SI、VCVTSI2SD、
VCVTSD2SS、VCVTSS2SD，共 11 个 form。VCMPSD 使用 imm8 模板；VBLENDVPD
使用已有 /is4 模板，支持 XMM/YMM，W=0，低四位忽略。所有寻址、尾部 imm8 或
/is4 读取完成后才提交结果，并以最终长度修正 RIP/EIP。

三个含 GPR 的新增转换各分为 32/64 位 form。`pno_form_desc_t.width` 对这些新
form 表示 GPR 宽度，`pno_ins_t.vec_width` 仍为 128；不能因 GPR 归一化到相同
寄存器槽而丢失 W 的意义。没有新增实例字段或公共写回动作。
Legacy CVTTSD2SI 的 REX.W 通过精确 W 分派表选择 form。VEX VCVTTSD2SI 检查
保留 vvvv；VCVTSI2SD 的 vvvv 是源操作数。两个新 VEX 整数转换的 W=1 目前仅
支持 64 位模式，16/32 位模式仍返回 UNSUPPORTED；这些是合法但未实现的形式，
不是 INVALID。W=0 和两个纯浮点转换覆盖 16/32/64 位模式；L 忽略。

只新增两个隔离在 `dec_vec_ext.c` 的发射器，其他新操作复用既有模板。ANDNPD
和 VCVTSS2SD 使用共享 WIG 表；legacy CVTTSD2SI 仅为 W1 增加必要的表，W0
复用原表。公共解析、旧发射器和旧入口实现不变，失败保持完整事务回滚。

### 2026-10-23：UNPCKLPD / SQRTSS / FRNDINT / CMPSD / FPATAN

按 libm 频率新增五个 legacy form，复用现有发射器；分派表数量保持 34，
发射器数量保持 75。UNPCKLPD、SQRTSS 和 CMPSD 支持寄存器/内存源，
16/32/64 位地址模式及 64 位模式 REX 扩展；REX.W 不改变这三个 form。
CMPSD 是 `F2 0F C2 /r ib` 的标量浮点比较，保存完整 imm8，并使用最终指令
长度修正 RIP。它在已有 F2 W0/W1 两个表中使用相同 form，不复制分派表。
SQRTSS、CMPSD 的向量宽度固定为 128；本轮不增加 VEX/EVEX 形式。

FRNDINT (`D9 FC`) 和 FPATAN (`D9 F3`) 使用 x87 精确 ModRM 分组，
描述为零显式操作数，向量宽度为 0。隐式 x87 状态属于执行语义，本轮只补 Decode。
全部 fallible 读取仍在结果提交前完成。直接 opcode 路径在 15 字节上限处先报
TOO_LONG；x87 分组选择字节缺失时仍按既有顺序先报 TRUNCATED。新增边界用例
分别锁定这两种顺序，以及 CMPSD 寻址完成但立即数缺失时的全量事务回滚。

### 2026-10-23：VXORPS 与 x87 高频形式

新增 VXORPS（VEX XMM/YMM）、FSUBR 两种寄存器方向、FCMOVNE、FSUB m32fp、
FNCLEX，共五个 form。VXORPS 复用 packed 三操作数模板，L 选择 128/256，W 忽略；
没有扩展 EVEX。FSUBR 在 D8 /5 的顺序是 ST0,STi，在 DC /4 是 STi,ST0；
FCMOVNE 的 DB /1 固定 ST0,STi。生成器分别复用 FADD、FCMOVE 的发射逻辑，
保留各自独立的操作名及 form。x87 寄存器不应用 REX 扩展，vec_width 为 0。

FSUB_M32 仅接受 D8 /4 的内存形式，form 本身区分 m32fp；复用 FMUL 的内存
解析器，避免已有 FSUB→FADD 寄存器别名产生一个重复发射器。其内存操作数的
width 仍表示地址宽度，不能当作 32 位数据宽度。FSUB m64fp、FSUBR 内存形式
本轮仍未实现。FNCLEX 仅为 DB E2 的精确 ModRM 形式，零显式操作数。

公共前缀解析、提交和失败回滚实现未变。x87 分组缺少 ModRM 时保持 TRUNCATED
优先；已选中形式后的受检读取保持既有 TOO_LONG/TRUNCATED 顺序，包括 SIB
缺失与 SIB 已在、但后续位移超长的区别。所有寻址成功后才写输出，RIP 使用
最终长度。发射器和分派表数量仍分别为 75、34；本轮只扩展 Decode，未增加 Lift。

### 2026-10-23：FADD m32fp / MULPD / FISTP m32int / ADDPD / VADDSS

新增五个 form，全部复用既有发射器。FADD_M32 仅分派 D8 /0 的内存形式，
沿用 FSUB_M32 的 FMUL 内存发射器；FISTP_M32 仅分派 DB /3 的内存形式，
复用普通单内存模板。二者都只有一个显式内存操作数，ST0 的读写/弹栈属于
隐式执行语义。独立 form 分别保留 m32fp 与 m32int 含义，不把动态内存地址
width 当作数据宽度，也不新增运行时宽度字段。FADD m64fp、FISTP m16/m64
仍未实现；DB /3 的寄存器编码保持原有分组语义。

MULPD、ADDPD 分别为 66 0F 59/58 的 legacy XMM 形式；REX.W 不改变 form。
VADDSS 使用现有 F3 VEX 分派表，WIG/LIG，所有模式的 W=1 都支持，L=1 仍为
XMM/vec_width=128；固定128元数据在描述表与生成器中同步。它不继承此前两个
VEX 整数转换在非64位模式 W1 的范围限制。本轮未添加 EVEX 或 packed VEX 兄弟形式。

公共读取和提交点不变：x87 分组缺 ModRM 先报 TRUNCATED，flat SSE/VEX 的
受检 ModRM 读取在长度上限先报 TOO_LONG；保留 SIB 缺失与位移超长的原有次序。
全部可能失败的寻址解析完成后才写结果，失败完整回滚，RIP 使用最终长度。

### 2026-10-24：FISTP m64int / ANDNPS / UNPCKLPS / MOVLPS store / FYL2XP1

新增五个 form，复用现有75个发射器和34张分派表，分组数仍19。
FISTP_M64 仅匹配 DF /7 内存形式，与 FISTP_M32 共用单内存模板；数据宽度由
独立 form 区分，动态内存 width 仍表示寻址宽度。FYL2XP1_DNONE 精确匹配 D9 F9，
没有显式操作数，隐式 x87 栈作用留给后续 Lift。FISTP m16 和 FYL2X 尚未实现。

ANDNPS、UNPCKLPS 分别为 0F 55/14 的 legacy XMM 形式；MOVLPS_ME_RV 是
0F 13 的 m64 存储，操作数顺序为内存、XMM。REX.W 不改变这些形式，REX.R/B/X
扩展对应寄存器和地址。MOVLPS 的 vec_width=128 表示寄存器宽度，m64 数据含义
由 form 保留。存储形式在写结果前拒绝 mod=3，沿用现有 memory-only 发射器。

同时修复 0F12 的既有错误：MOVHLPS 寄存器发射器曾把 MOVLPS 内存加载编码
当成寄存器形式接受。现在在任何输出写入前返回 UNSUPPORTED；保留 flat
受检 ModRM 读取，因此长度上限缺 ModRM 仍先报 TOO_LONG。没有通过改成组
分派来改变这个顺序；MOVLPS load 本身仍未实现。

x87 分组缺 ModRM 仍先报 TRUNCATED。寻址的 SIB/位移检查顺序、成功后写入
和失败全量回滚机制不变。新增形式仅增加静态数据，MOVHLPS 校验使本次代码段
增加16字节；公共 decode/probe 机器码不变，后续向量代码地址移动16字节。
本轮仅扩展 Decode，未添加 Lift 或未列出的 VEX/EVEX 兄弟形式。

### 2026-10-24：CMPSS / FCMOVNBE / VMULPD / FSUBR m32fp / FCOMP m64fp

新增五个 form，vector form 290→295；发射器
75、分派表 34、分组 19。
CMPSS 是 F3 0F C2 /r ib 的 legacy 标量比较，固定 XMM/vec_width=128，保存完整
8 位立即数，包括谓词定义范围之外的高位。REX.W 不改变形式；内存地址和尾部
imm8 均成功读取后才提交结果，RIP 修正使用包含 imm8 的最终长度。

FCMOVNBE 的 DB /2 仅匹配寄存器形式，显式顺序为 ST0,STi；复用 FCMOVE
发射逻辑，但保留独立条件名和 form。x87 寄存器忽略 REX 扩展，vec_width=0。
FSUBR_M32 仅匹配 D8 /5 内存形式，复用已有 FMUL 单内存模板；FCOMP_M64
仅匹配 DC /3 内存形式，使用普通单内存模板。两者的内存数据宽度及 x87 隐式
栈作用由 form 保留，动态内存 width 仍表示地址宽度。

VMULPD 使用 VEX.66.0F 59 /r 的三操作数模板：L=0/1 对应 128/256，W 忽略；
C5/C4 和 16/32/64 位模式均覆盖。沿用共享分派表，不增加 W/L 专用发射器。
本轮未扩展 EVEX VMULPD、VCMPSS/CMPPS、FSUBR m64fp、FCOMP m32fp/寄存器
或其他相邻未列出形式，也未添加 Lift。

x87 分组缺 ModRM 仍先报 TRUNCATED；flat SSE/VEX 受检 ModRM 到达15字节
上限时仍先报 TOO_LONG。保持 SIB 缺失、位移超长、尾部立即数缺失的检查顺序，
所有可能失败的解析在写结果前完成，失败保持完整输出、cursor 和 IP 回滚。
`.text` 和 `.pno_decode_ext` 大小不变，只读数据 +200 B；逐字节核对最终可执行文件，`.text` 的 138,675 B 中仅 3 个立即数字节变化：pno_finish_ins 的 0x4129、pno_decode_general 的 0x9a9c、pno_form_info 的 0x23ea0，均由 0x302→0x307。五个向量 form 插入在 SYSEXIT64/FORM_COUNT 之前，因此两处 form 边界比较和一处 SYSEXIT64 form 赋值更新常量；没有增加、删除或改变指令长度。公共 decode/probe 入口、向量解析与扩展发射器代码不变，已有 PNO 符号地址不变。

### 2026-10-24：VMULSS / FSUB m64fp / FADD m64fp / VCOMISS / VUNPCKLPD

新增五个 form，vector form 295→300；发射器
75、分派表 34、分组 19。
VMULSS 是 VEX.F3.0F 59 /r 的三操作数标量乘法，沿用固定128位模板，
W/L 不改变标量宽度。VCOMISS 是 VEX.0F 2F /r，两个显式操作数、固定128位；
保留 vvvv 字段必须合法，前缀检查在写结果前完成。

FSUB_M64、FADD_M64 分别仅接受 DC /4、DC /0 内存形式，复用现有单内存
解析和写出模板，保留各自 m64fp form；x87 隐式 ST0 作用属于后续 Lift。
动态内存 width 仍表示地址宽度，m32fp/m64fp 数据宽度通过独立 form 区分；
新增形式不改变已有寄存器方向和 m32fp 形式。

VUNPCKLPD 使用 VEX.66.0F 14 /r 的三操作数 packed 模板，L=0/1 对应
128/256，W 忽略；C5/C4 和16/32/64位模式由 golden/矩阵覆盖。
本轮仅 Decode，未添加 Lift 或未列出的 EVEX、相邻操作形式。

x87 分组缺 ModRM 仍先报 TRUNCATED，flat VEX 受检 ModRM 到达15字节
上限时仍先报 TOO_LONG。SIB 缺失、位移超长的检查顺序和失败完整输出、
cursor/IP 回滚保持不变；全部可能失败的解析结束后才提交结果。
`.text` 和 `.pno_decode_ext` 大小不变，只读数据 +200 B；逐字节核对实际可执行文件，`.text` 138,675 B 中3 个字节变化；变化均为立即数：pno_finish_ins 0x4129 的 0x307→0x30c、pno_decode_general 0x9a9c 的 0x307→0x30c、pno_form_info 0x23ea0 的 0x307→0x30c；完整反汇编的指令地址和长度保持一致，没有增加或删除指令；公共 decode/probe 入口逐字节不变；向量解析及扩展发射器代码段逐字节不变，已有 PNO 符号地址不变。

## 2026-10-25：VFMADD132PD / F2XM1 / MOV r8, imm8 / UNPCKHPD / FDIVR ST0, ST(i)

按 libm 出现频率 6/5/5/5/4 逐项补齐，新增四个 vector/FPU form 和一个基础整数 form；vector form 300→304，发射器75→78，分派表34、分组19保持不变。libm 未支持数105→99→94→89→84→80，最终143,290/143,370已支持；libc/bash/ls未支持数保持0/1/31。基线为上一批完成后的工作区快照，不是 Git HEAD。

VFMADD132PD覆盖VEX.W1的XMM/YMM寄存器和内存形式，W0 packed-single及EVEX兄弟形式不在本次范围；性能语料只有6个XMM实例，YMM只做正确性验证。MOV B0–B7覆盖三种模式、AH–BH、REX低字节寄存器和REX.B扩展，66不改变立即数字节数；保留已有通用整数的REP策略，F2/F3前缀MOV仍为UNSUPPORTED。FDIVR仅新增D8 /7的ST0,ST(i)，DC反向形式和内存形式仍未实现。

错误顺序保持既有解析规则：x87分组缺失选择字节在15字节边界仍先返回TRUNCATED；平面SSE/VEX的ModRM及MOV立即数读取保持TOO_LONG先于TRUNCATED；SIB缺失与后续位移超长顺序不变。新增F2XM1、UNPCKHPD、FDIVR在已读ModRM后、操作数解析/写入前拒绝LOCK；MOV读取imm8成功后拒绝LOCK，再写输出。失败时输出、cursor及IP完整回滚。未扩大旧x87/SSE发射器的LOCK校验范围。

代码体积相对基线：.text +48 B，.pno_decode_ext +1786 B，合计+1834 B；.rodata +232 B。VFMADD132PD复用现有发射器。三个新legacy发射器隔离在扩展段，避免把LOCK检查加入旧热点。F2XM1删去不可达内存解析后只增加63 B。MOV首版直接加入大switch使.text增加800 B，并在最终累计检查中确认慢整数混合流约9–11%退化；switch内调用小函数的试验体积更大，亦舍弃。最终在原大switch之前单独分流MOV，解析、LOCK校验、操作数构造和收尾都在扩展函数完成；公共.text增量降至48 B，原慢整数switch不再增加case。

[完整性能和验证报告](../../research/decoder/bench/libm-next-coverage-2026-10-25.json)。本轮仅Decode，未增加Lift。

## 2026-10-25：FCMOVNU / FPREM / FYL2X / VUCOMISS / FNSTSW m16

按 libm 出现频率4/4/4/4/3逐项补齐，新增5个form、19个实例。libm未支持数80→76→72→68→64→61，最终143,309/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 304→309，发射器78→79，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

FCMOVNU复用FDIVR的ST0、ST(i)输出形状；FPREM和FYL2X复用F2XM1的固定编码无操作数形状。VUCOMISS复用VCOMISD的保留vvvv校验和寄存器/内存解析，支持C5/C4、WIG/LIG、固定128位向量宽度。FNSTSW m16为DD /7内存形式，使用独立扩展段发射器；既有DF E0的AX形式保持不变，两个form在差分中分别匹配Fnstsw_m2byte和Fnstsw_AX。此轮仅扩展Decode。

代码体积相对基线：.text +0 B，.pno_decode_ext +1006 B，合计+1006 B；.rodata +200 B。前四项复用已有发射器；新增内存发射器的全部可失败解析位于输出写入之前。

最终59组原始基线/最终版本独立计时及同进程配对均完成。主配对after/before范围-1.11%～+1.30%，基线副本control范围-1.43%～+1.78%。关键路径：普通整数-0.76%、SSE寄存器-0.66%、C5 -0.20%、RIP +0.12%、VEX内存+0.04%、SIB+disp32 -0.17%、整数/SSE/向量混合流-0.75%、慢整数-0.38%、BMI约0.00%。上一批保护项VFMADD132PD +0.07%、F2XM1约0.00%、MOV r8,imm8 -0.01%、UNPCKHPD -0.21%、FDIVR -0.02%。

VCOMISS是主配对唯一超过+1%的项目：after +1.30%、control +1.78%；追加独立复测+1.4%，配对复测+0.49%、control +2.04%。交换版本位置后，旧版相对新版仍慢+0.23%（control +1.26%）；相同新版A/A为-0.22%（control -0.12%）。这些结果显示位置/布局和运行波动影响，未发现稳定归因于新版的退化证据，不能宣称所有布局下绝对零退化。

前四步只新增表项，现有发射器复用；最终仅新增FNSTSW内存发射器。现有函数地址和大小保持不变，机器码变化限于四个函数中的form编号、数量上限及相应表偏移，没有增加公共入口指令或移动后续向量代码。所有逐步超2%的独立计时异常均追加复测和配对检查，详细原始样本保存在JSON。

[完整性能和验证报告](../../research/decoder/bench/libm-status-coverage-2026-10-25.json)。

## 2026-10-25：FXTRACT / FLDLN2 / FFREEP / MAXSD / VMOVDDUP

按libm出现频率3/3/3/3/3逐项补齐，新增5个form、15个实例。libm未支持数61→58→55→52→49→46，最终143,324/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 309→314，发射器79→80，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

FXTRACT、FLDLN2复用带LOCK校验的固定x87无操作数发射器。FFREEP为DF /0寄存器形式，独立小发射器输出ST(i)，不隐式添加ST0。MAXSD为F2 0F 5F，复用UNPCKHPD的校验和寄存器/内存形状；固定128位向量宽度，内存数据宽度由MAXSD操作标识为64位。VMOVDDUP复用VCOMISD的保留vvvv校验及操作数形状，但保留动态向量宽度：XMM形式读取xmm/m64，YMM形式读取ymm/m256，WIG。性能语料仅有3个XMM实例；YMM通过golden和iced矩阵验证。legacy MOVDDUP、EVEX VMOVDDUP及MAXPD/MAXPS/MAXSS未在本轮增加。此轮仅扩展Decode。

代码体积相对基线：.text +0 B，.pno_decode_ext +82 B，合计+82 B；.rodata +200 B。四项复用现有发射器，只有FFREEP增加扩展段函数。保持所有可失败解析及校验先于输出写入。

最终64组原始基线/最终版本独立计时及同进程配对均完成。主配对after/before范围-0.83%～+0.40%，基线副本control范围-0.83%～+1.52%。关键路径：普通整数-0.01%、整数混合流+0.09%、SSE寄存器-0.66%、C5约0.00%、RIP -0.09%、VEX内存-0.10%、SIB+disp32 -0.21%、整数/SSE/向量混合流+0.40%、慢整数+0.06%、BMI +0.06%。

上一批保护项FCMOVNU -0.05%、FPREM约0.00%、FYL2X +0.06%、VUCOMISS -0.05%、FNSTSW m16 +0.04%。未发现稳定的版本退化证据，但不能据此承诺所有布局下绝对零退化。

累计独立首轮异常为scalar_mix +4.92%、无基址SIB +6.50%、MOV r8,imm8 +2.67%；额外独立复测分别为-0.3%、-1.6%、-6.9%，追加配对分别为-0.38%、-0.11%、+0.02%（control -0.44%、-0.05%、+0.07%），未复现首轮变慢。负值不作为本轮提速结论，保留原始波动样本。每个步骤独立计时超过+2%的异常也均追加独立复测和同进程配对。

现有函数地址和大小保持不变，四个已有函数的机器码变化仅为form编号、数量上限和对应表偏移常量，没有增加公共入口指令或移动后续向量代码。新增FFREEP发射器隔离在扩展段；其余四项复用现有发射器。

[完整性能和验证报告](../../research/decoder/bench/libm-extract-coverage-2026-10-25.json)。

## 2026-10-25：VFMADD213PD / VCVTPD2PS / VEXTRACTPS / FCMOVBE / FLDL2E

按libm出现频率3/3/3/2/2逐项补齐，新增6个form、13个实例。libm未支持数46→43→40→37→35→33，最终143,337/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 314→320，发射器80→81，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

VFMADD213PD覆盖VEX.W1的XMM/YMM寄存器和内存形式，复用已有FMA发射器；W0 packed-single及EVEX形式不在本轮范围。VCVTPD2PS支持C5/C4、WIG、L0/L1，复用保留vvvv校验的比较形状；其vec_width记录源/编码宽度128或256，目标始终XMM（128位）。差分同时约束源宽度和目标XMM，不能把vec_width一律解释成所有操作数的位宽。

VEXTRACTPS分为MG32和MG64两个静态form：W0支持16/32/64位模式，W1支持64位模式；沿用已有混合GPR/向量转换策略，W1在16/32位模式返回UNSUPPORTED，专门测试确认回滚。静态width为寄存器目标的32/64位宽，内存目标始终m32，向量源始终XMM。L必须为0且vvvv保留；这些检查先于内存/立即数读取，W1非64位的范围检查在编码合法性检查之后。保留完整imm8，RIP修正使用包含立即数的最终长度。独立扩展发射器在全部可失败读取完成后才写输出。

FCMOVBE为DA /2寄存器形式，复用带LOCK拒绝的ST0、ST(i)形状；FLDL2E精确匹配D9 EA，复用固定x87无操作数形状。此轮仅扩展Decode，不新增Lift。真实计时中的FMA、VCVTPD2PS仅含XMM源，VEXTRACTPS仅含W0；YMM和W1范围由golden及iced矩阵验证。

代码体积相对基线：.text +0 B，.pno_decode_ext +1434 B，合计+1434 B；.rodata +304 B。四项复用现有发射器，只有VEXTRACTPS新增发射器。

最终版本与本轮原始基线比较，69条保护流的同进程before/after/control配对中，after中位变化范围为−1.94%至+0.48%，未观察到可复现的保护路径退化。上一批FXTRACT、FLDLN2、FFREEP、MAXSD、VMOVDDUP的配对变化依次为−0.05%、+0.03%、+0.19%、−0.04%、+0.04%。逐项独立计时中的异常均进行了独立重测及基线副本配对；最终独立计时超过+2%的SSE内存、整数/向量内存混合流、FDIVR、FXTRACT、FLDLN2另行复查，独立重测分别为+1.3%、+1.9%、+0.8%、−3.0%、+1.3%，配对复查分别为−0.06%、−0.05%、−0.20%、+0.04%、−0.04%。独立进程仍有布局/运行波动，不能据单轮数值宣称严格零退化。

已有函数的地址、大小及静态指令条数均保持不变。VEXTRACTPS新增1434字节扩展发射器，使.rodata起址后移4096字节；23个已有函数的字节变化仅包含142处RIP相对数据寻址位移和4处form/数量常量，没有新增旧路径指令或栈访问。.text增量0字节，.pno_decode_ext增量1434字节，.rodata增量304字节。新增指令真实libm实例的PNO/iced中位耗时比约1.33×、1.29×、1.35×、2.51×、2.75×，本轮补齐能力，并未消除新路径与iced的性能差距。

[完整性能和验证报告](../../research/decoder/bench/libm-convert-coverage-2026-10-25.json)。

## 2026-10-28：普通整数与混合流退化修复

根因包含公共出口的额外控制流和明显的布局敏感性。SSE vec_width正确性修复把form范围判断放到所有快速路径的提交出口，普通ALU也执行；硬件计数器中ALU分支数由22增到24。最终ALU指令数约136→133、分支24→22、周期24.3→20.6；整数混合流分支28.0→26.7、SSE寄存器分支35.0→33.7，回到旧基线水平。MOVD/MOVQ两种源代码写法生成的.text与.pno_decode_ext完全相同，不能解释退化。仅将原有代码链接位置移动16字节，ALU两轮独立计时分别快14.3%和16.7%；移动64字节基本不变。纯布局效应不可忽略，不能将所有周期差异归于新增指令，也不能把不同实验的百分比相加分摊。

先尝试在解析时准备局部宽度，整数获益但SSE相对旧基线仍慢约1–1.7%，没有保留该方案。最终把整数、SSE、VZERO的宽度写入分成成功出口，仍共享头部提交；分别写0、128、256，不将宽度变量跨解析过程保活，不再在普通整数出口比较form。所有出口都在可失败读取完成后执行，未改动错误判定与事务回滚逻辑，也没有新增填充或对齐要求。

相对本轮修改前版本，最终方案的配对中ALU快7.6%、整数混合流快5.2%、SSE寄存器快2.6%、整数/SSE/向量混合流快2.2%、整数/向量混合流快3.4%。相对10月25日退化前基线，两种链接顺序下ALU变化−0.27%/−3.11%，整数混合流+0.01%/+0.14%，SSE寄存器−0.76%/−0.18%；两条向量混合流均恢复到约±1%内。C5/RIP/SIB换序复查分别+0.38%/+0.56%/+0.65%，未观察到此前量级的稳定退化。MAXSD和EVEX掩码首轮配对异常在换序后分别−2.65%/−0.03%，仍保留原始样本，不宣称每种布局绝对零退化。

最近新增的VFMADD213PD、VCVTPD2PS、VEXTRACTPS、FCMOVBE、FLDL2E包含在74条保护流中。另对PEXTRW、PCMPGTW、PCMPGTD与本轮修改前版本单独比较：配对约+0.43%（同源control +1.62%）、−4.25%、−4.27%。主代码段减少752字节，扩展段与.rodata不变，form/发射器数量不变。

每个源代码实验都跑8项Release测试、四份真实语料iced差分及iced性能对比。最终ASan/UBSan、pattern初始化各8项通过；保留2226个事务用例和27116组守护页full/probe检查，83个语义负向对照通过。新增15条连续解码元数据用例，经iced probe核对编码，验证SSE/整数/VZERO交替复用输出时宽度不会残留。真实语料未支持数libc/bash/ls/libm为0/0/3/33，无长度、语义、寄存器、位移、立即数差异。

性能固定CPU8并串行运行；独立计时每组7轮交错、3轮预热；配对9轮，含字节相同的基线副本control，额外交换库链接顺序。配对offset 0/8/32始终表示输出缓冲区相对64字节对齐地址的偏移，C5同理，输入位置不变。硬件计数以整个基准进程计数除以实际解码条数（含预热/首次计数），包含基准循环及少量进程开销；用于同语料差异，不等于独立解码函数的绝对指令数。

[完整实验与验证报告](../../research/decoder/bench/alu-width-optimization-2026-10-28.json)。

## 2026-10-28：FDIVR ST(i), ST0 / FLDLG2 / FDIV m64fp / MINSD / MAXSS

按libm频率2/2/2/2/2补齐五项，共10个实例；未支持数33→31→29→27→25→23，最终143,347/143,370已支持。libc/bash/ls未支持数保持0/0/3。基线是刚完成公共出口修复的工作区快照，不是Git HEAD。按源码统计，vector form由323增至328（此前摘要322未计全）；发射器82→83，分派表34、分组19不变。

FDIVR ST(i),ST0覆盖DC /6寄存器形式，保留既有D8 /7的ST0,ST(i)形式，新增小型隔离发射器明确区分操作数顺序并拒绝LOCK；FLDLG2精确匹配D9 EC，复用带校验的无操作数发射器。FDIV m64fp覆盖DC /6内存形式，复用FNSTSW内存形状的地址解析和LOCK校验；FDIV_M64身份保留64位浮点内存语义，内存操作数的addr_width仍表示寻址宽度。FDIV m32fp仍未支持。MINSD（F2 0F 5D，m64）和MAXSS（F3 0F 5F，m32）复用已校验的SSE形状，向量宽度固定128，内存数据宽度由操作标识区分，支持寄存器/内存、REX扩展、三种模式；本轮不增加VEX/EVEX变体。仅扩展Decode，不新增Lift。

重新生成时发现PEXTRW的手改发射器未完整反映在生成器中：已把ModRM.rm+REX.B来源、LOCK及mod=11检查纳入生成器，并将描述表来源从OPC更正为RM；保持既有h82编号和机器码，后续生成器幂等检查通过。其余旧发射器编号保持不变。移除被新FDIVR和MAXSS形式取代的两条旧UNSUPPORTED断言。

代码体积相对基线：.text +0 B，.pno_decode_ext +106 B，.rodata +200 B。只有FDIVR反向形式新增发射器，另外四项复用现有实现；公共入口及刚修复的整数/SSE提交逻辑没有改动。

最终以刚修复整数/混合流的原始快照为基线，对77条既有保护流进行独立进程PNO/iced对比，并对14条关键路径及7条独立计时异常路径进行同进程before/after/control复核。21条配对结果中位变化为−1.17%～+0.89%：ALU +0.04%，普通整数混合流−1.17%，SSE寄存器+0.81%，C5内存+0.06%，RIP立即数−0.42%，VEX内存−0.02%，SIB+disp32 −0.23%，EVEX内存+0.06%，整数/SSE/向量混合流+0.53%，整数/向量混合流+0.23%。这些测量未发现可重复的明显退化；不把亚百分比变化解释为确定的性能收益或损失。

独立进程计时中7条路径曾慢2.14%～13.50%，复核配对均回落至−0.30%～+0.89%。各步骤同样做异常复核：FDIV m64阶段simd_imm首次配对+2.27%，复测+0.63%；MAXSS阶段混合流首次+1.09%，复测+0.77%，同源control也为+0.73%。因此保留这些原始异常及复核数据，不按单轮结果认定回归。主机绝对耗时波动较大，新增五项的PNO/iced差距仍约1.61～2.69倍，此次是覆盖补齐，未解决这些路径的性能差距。

静态比较确认所有既有函数的地址、大小和指令数量保持不变；公共入口、旧向量发射器及PEXTRW h82机器码逐字节一致。四个既有辅助函数仅因新增5个form而改变边界/ID立即数和对应表项引用位移，没有为已有路径增加指令。新增反向FDIVR代码位于独立扩展段。错误判定顺序和失败回滚由逐步事务测试及最终2330个事务用例、28331对受保护边界测试验证；性能结论只适用于本次语料、机器和测量范围。

[完整报告](../../research/decoder/bench/libm-div-minmax-coverage-2026-10-28.json)。

## 2026-11-04：CVTDQ2PD / CVTTPD2DQ / CVTPD2PS / VPERMILPD / VUNPCKHPD

按libm频率补齐CVTDQ2PD、CVTTPD2DQ、CVTPD2PS、VPERMILPD立即数形式和VUNPCKHPD，各2个实例，共10个。未支持数23→21→19→17→15→13，最终143,357/143,370已支持；libc/bash/ls未支持数仍为0/0/3。基线为上一批FDIVR/FLDLG2/FDIV m64fp/MINSD/MAXSS完成后的工作区快照。vector form由328增至333，发射器83→84，分派表34、分组19不变。

前三项为legacy SSE2形式：CVTDQ2PD使用F3 0F E6，源内存64位；CVTTPD2DQ使用66 0F E6，源内存128位，区别于F2 0F E6的CVTPD2DQ；CVTPD2PS使用66 0F 5A，源内存128位。三者输出均为XMM，vec_width固定128；内存addr_width表示寻址宽度，数据宽度由form身份区分。复用已有带LOCK检查的SSE发射器。

VPERMILPD仅补齐VEX 66 0F3A 05 /r ib立即数形式，支持XMM/YMM、W0（W1为INVALID），要求保留vvvv字段为1111b。其“REG/RM/IMM+reserved-vvvv”形状新增一个扩展段发射器，复用已有保留vvvv校验与立即数读取器，并额外检查W=0；寄存器控制向量形式、EVEX形式仍未补齐。VUNPCKHPD补齐VEX 66 0F 15三操作数XMM/YMM形式，复用既有三操作数发射器。两者保留全部立即数或vvvv源寄存器信息，支持16/32/64模式、扩展寄存器、SIB、RIP/EIP及地址宽度覆盖。移除被新支持形式取代的VUNPCKHPD旧UNSUPPORTED断言。本轮仅Decode，没有增加Lift。

相对本轮基线，.text +0 B，.pno_decode_ext +1148 B，.rodata +200 B。详细函数布局及反汇编比较保存在报告中。

每一步分别对82、83、84、85、86条既有保护流进行PNO/iced对比，并将新补齐形式加入后续保护集；独立计时异常经同进程配对复核。CVTPD2PS阶段FMA213PD首次配对+1.15%，复测+0.16%（同源control +0.07%）；VUNPCKHPD阶段ALU独立复测+2.9%，配对−0.30%（control −0.38%），未重现退化。

最终版本相对本轮起始基线再次对比82条保护流，并对19条关键路径和额外异常流进行共23条同进程配对复核。最终配对中位变化为-2.33%～+0.56%：ALU −1.15%，整数混合流−2.33%，SSE寄存器+0.10%，C5内存−0.01%，RIP立即数−0.75%，VEX内存−0.10%，SIB+disp32 +0.52%（control +0.79%），EVEX内存+0.41%（control +0.27%），整数/SSE/向量混合流+0.27%，整数/向量混合流+0.02%。上一批FDIVR反向形式、FLDLG2、FDIV m64fp、MINSD、MAXSS均参与最终配对，未发现稳定退化。

最终独立计时中6条流曾出现2.64%～12.36%的变慢，交错复测及配对后均回到基线附近；原始结果和复测数据一并保留。配对中的负向变化不作为确定优化收益，本轮目标为覆盖补齐。新增五项实际libm实例的PNO/iced耗时比约1.14～1.94倍，尚有性能差距。

反汇编确认全部既有函数地址、大小和指令数量保持不变；差异为142处RIP相对表引用位移、四处form编号或边界立即数，没有新增旧路径指令。新VPERMILPD发射器位于扩展段，前三项转换与VUNPCKHPD复用既有实现。错误顺序和失败回滚由逐步事务测试及最终2506个事务用例、30374对受保护边界测试验证。

[完整报告](../../research/decoder/bench/libm-packed-coverage-2026-11-04.json)。

## 2026-11-04：FDIVR m32/m64 / FLDL2T / FUCOMPP / FPREM1

按libm频率继续补齐FDIVR m32fp、FLDL2T、FDIVR m64fp、FUCOMPP和FPREM1，各1个实例。未支持数13→12→11→10→9→8，最终143,362/143,370已支持；libc/bash/ls未支持数仍为0/0/3。基线为上一批CVTDQ2PD/CVTTPD2DQ/CVTPD2PS/VPERMILPD/VUNPCKHPD完成后的工作区快照。vector form由333增至338，发射器仍84，分派表34、分组19不变。

FDIVR m32fp与m64fp分别使用D8 /7和DC /7的内存形式，复用现有checked内存发射器；严格区分m32、m64和两种寄存器方向。FLDL2T精确匹配D9 E9，FUCOMPP为DA E9，FPREM1为D9 F5，均复用带LOCK检查的无操作数发射器，输出op_count=0、vec_width=0。支持16/32/64模式、可适用的前缀、16/32/64位寻址和RIP/EIP/SIB；数据宽度由form身份区分，内存addr_width表示寻址宽度。本轮仅Decode，没有增加Lift。

五项覆盖本身不新增机器码，只读表与操作名称增加232 B。最终接受版本相对本轮基线：.text +0 B，.pno_decode_ext +0 B，.rodata +232 B。性能定位与专用入口试验结论见下文。

每一步分别对87、88、89、90、91条既有保护流进行PNO/iced对比，并把新补齐形式纳入后续保护集。FDIVR m32阶段标量FMA首次配对+1.25%，复测+0.59%（同源control −0.01%）；其他独立进程异常均经交错计时和配对复核，未发现稳定退化。

分层微基准首先测得FLDL2T完整API约15.37ns、预解码vector入口7.62ns、发射器+头部写回3.21ns；FDIVR RIP内存形式分别约20.92/12.07/8.39ns。复测相同基线分别为13.77/7.10/3.11ns与18.73/10.54/7.97ns，说明绝对耗时存在环境波动。这些实验每次重置单条解码状态，只用于定位入口和分派范围，收益判断以真实流的配对计时为准。

尝试并撤回两种专用入口：第一种保留原通用体，新增512B扩展段的x87分派，虽然部分x87流加速，但字符串流重复配对稳定变慢5.35%/6.44%（control +0.10%/+0.35%），因此不保留。第二种改为共享legacy单字节入口，增加752B，正确性通过；16条目标流及7条同进程配对中，新增x87多数改善仅0.49%～0.88%，FPREM1与一条字符串流有反向波动，收益不足以支持代码增长，也不保留。最终仅保留五项复用已有发射器的指令覆盖和连续流回归测试。

最终版本对本轮起始基线再次跑完87条保护流，并对关键路径及独立计时异常做26条同进程配对。配对中位变化范围-2.62%～+0.62%，各路径的原始结果与control均保存在报告中；整数、混合流、SSE、C5、RIP、SIB及上一批转换/重排路径未发现稳定退化。不把小幅负向变化解释为确定性能优化。新增五项实际libm实例仍约为iced耗时的2.48～2.80倍，性能差距主要仍在公共入口、分派和结果提交链路。

代码体积相对基线：.text +0B、.pno_decode_ext +0B、.rodata +232B，.data.rel.ro不变。所有既有函数地址、大小和指令数量保持不变；机器码差异仅三处表引用位移、四处form编号或边界常量。两种入口原型的源码改动已撤回。连续流测试扩为20条指令，验证带掩码EVEX→x87→SSE→x87内存→整数时的宽度、掩码、清零属性及full/probe一致性。最终2581个事务用例、31152对边界测试、115个语义负向对照通过，错误顺序和失败回滚正确。

[完整报告](../../research/decoder/bench/libm-x87-tail-coverage-2026-11-04.json)。

## 2026-11-04：FCOMPP / CVTSD2SI / ADDPS / MINSS / CVTSS2SI

按libm出现频率逐项补齐FCOMPP、CVTSD2SI、ADDPS、MINSS和CVTSS2SI，各1个实例。未支持数8→7→6→5→4→3，最终143,367/143,370已支持；libc/bash/ls未支持数仍为0/0/3。基线为上一批FDIVR m32/m64、FLDL2T、FUCOMPP和FPREM1完成后的工作区快照。vector form由338增至345（两种转换各含r32/r64），发射器84→85，分派表34→35，唯一ModRM分组仍19。

FCOMPP精确匹配DE D9，复用checked无操作数发射器，op_count=0、vec_width=0。ADDPS使用0F 58、MINSS使用F3 0F 5D，复用checked SSE发射器，均为XMM；对应内存数据宽度128/32位，支持WIG与扩展寄存器。

CVTSD2SI使用F2 0F 2D（m64）、CVTSS2SI使用F3 0F 2D（m32），补齐32位与64位整数目标，共四个form；64位目标仅由64位模式下有效REX.W选择。66不产生16位目标。form.width保留GPR目标32/64，vec_width为128，内存addr_width仍表示寻址宽度，浮点源精度与转换/截断身份由op及form区分。本轮不增加VEX/EVEX形式或Lift。

iced确认66+F2/F3以及反向顺序均由F2/F3选择标量转换；旧mandatory-prefix选择优先66，导致这些有效编码返回UNSUPPORTED。仅在legacy 0F 2D修正该选择，其他opcode的选择规则保留。新转换共用一个追加于扩展段的checked GPR/VEC发射器，LOCK在寻址前拒绝，所有可能失败的读取完成后才写操作数，原有发射器编号保留。

CVTSS2SI将F3的W1分派从共享表3分离为表34，复制旧平坦行并保留W0/WIG映射。生成器将与WIG父表完全一致的三个ModRM分组复用原组号；已有19组的编号和原有selector绑定保持不变，DE组仅增加新FCOMPP的selector，避免复制864B分组单元。新增两条F3+W1保护流覆盖旧SSE行和CET分组。

相对基线：.text +112 B，.pno_decode_ext +1086 B，.rodata +1304 B，.data.rel.ro +8 B。详细布局、反汇编及分组一致性证据保存在报告。

每一步分别对94、95、96、97、98条既有保护流进行PNO/iced对比，把新补齐形式纳入后续保护集。CVTSD2SI阶段旧SSE内存样本独立复测+2.2%，配对回到+0.19%（同源control +0.02%）；其他独立计时异常均复核，未发现稳定退化。

最终版相对本轮起始基线再次跑完94条保护流，关键路径及异常流共37条同进程配对，中位变化范围-3.01%～+0.89%。ALU −0.27%，整数混合流−3.01%，SSE寄存器+0.33%，C5内存−0.32%，RIP立即数−0.41%，VEX内存+0.02%，SIB+disp32 −0.08%。SIB无基址独立计时+3.3%，配对+0.23%（control +0.27%），未重现退化。上一批FDIVR m32、FLDL2T、FDIVR m64、FUCOMPP、FPREM1均纳入最终配对，未发现稳定退化；W1旧SSE保护流+0.09%，旧CET分组−0.54%。这些小幅或负向变化不作为确定性能优化收益，全部原始结果与control一并保留。

代码仅新增一份受校验GPR/VEC发射器及必要的0F 2D组合前缀选择：.text +112B（含对齐），.pno_decode_ext +1086B（含对齐），合计1198B；.rodata +1304B、.data.rel.ro +8B，合计只读数据1312B。只有pno_vec_try_legacy_0f本体增大106B，其他既有函数大小和指令数量不变；后续向量代码地址随之移动，因此用性能门禁验证布局影响。三份W1 ModRM组共享原WIG组，避免864B复制，原组号和原selector绑定不变，DE组仅新增FCOMPP槽位。

新增五项真实libm实例的PNO/iced耗时比约1.61～2.55倍：FCOMPP仍有较大的公共入口开销；转换、ADDPS、MINSS也尚未追平iced。转换性能样本为真实出现的r64编码，r32与组合前缀由正确性及边界用例覆盖。133个语义负向对照检查比较/转换身份、截断区别、源精度和GPR宽度，均被拒绝。最终2914个事务用例、34838对受保护边界测试通过，错误顺序和失败回滚保持正确。

[完整报告](../../research/decoder/bench/libm-round-min-coverage-2026-11-04.json)。

## 2026-11-04：FSUBR m64fp / MOVUPD / VDIVSS

按 libm 样本频率逐项补齐 FSUBR m64fp、MOVUPD 和 VDIVSS，各出现 1 个实例。未支持数 3→2→1→0，最终 143,370/143,370 全部支持；libc/bash/ls 未支持数保持 0/0/3，ls 剩余 PACKUSWB×2、PSRLD imm×1。这里统计固定语料覆盖，完整 ISA 和 iced 的全部能力仍有差距。基线为上一批 FCOMPP、CVTSD2SI、ADDPS、MINSS、CVTSS2SI 完成后的工作区快照，不是 Git HEAD。vector form 345→349，发射器 85→86，分派表保持 35，唯一 ModRM 分组保持 19。

FSUBR m64fp 使用 DC /5，复用 checked x87 内存发射器，先完成读取再写结果，LOCK 在寻址前拒绝。严格差分区分 m32/m64、FSUB/FSUBR。MOVUPD 同时补齐 66 0F 10 加载与 66 0F 11 存储，支持寄存器/内存、WIG、扩展寄存器与 16/32/64 位模式；加载复用发射器，反向存储只新增一个扩展段发射器。VDIVSS 仅补 VEX F3 0F 5E，复用三操作数发射器，WIG/LIG、固定 XMM，全部 vvvv 源寄存器有效。本轮不增加 EVEX 或 Lift。

MOVUPD 和 VDIVSS 的 vec_width 均为 128，FSUBR 为 0；内存 addr_width 表示寻址宽度；FSUBR m64fp、MOVUPD、VDIVSS 的内存数据宽度由 op/form 区分，分别是 64、128、32 位。旧 ModRM 分组编号和单元绑定全部保留，只在原 DC 分组加入 FSUBR m64 的 /5 单元。

iced 确认 66 与 F2/F3 混用时，0F 10/11 由 F2/F3 选择 MOVSD/MOVSS，两种前缀顺序均如此。新增 MOVUPD 表行会暴露旧前缀优先级错误，因此在该 opcode 分支集中修正选择；原 0F 2D 转换规则保留。所有 legacy 0F 10/11 的 LOCK 在 checked ModRM 读取后、寻址与结果写入前拒绝：缺少 ModRM 时保留 TOO_LONG/TRUNCATED 优先级，已有 ModRM 时 INVALID 先于后续地址读取，失败恢复 cursor 和输出。

相对基线：.text +64 B，.pno_decode_ext +1072 B，.rodata +160 B，.data.rel.ro +8 B。只有存储形状增加发射器；已有公共入口之外的函数尺寸保持不变，部分后续函数地址随布局移动。报告保留归一化反汇编和中间失败性能候选的证据。

首版 VDIVSS 阶段将 MOVUPD 前缀修正放进公共前缀准备，导致部分转换和 CET 分组约 3% 的退化。两个前置分支候选仍有可重复退化，均未接受；最终保留既有前缀准备，将 0F 10/11 的修正放到 map/标量优先级判断之后，legacy 入口函数相对原始基线只增长 72 B。

最终相对本轮原始基线完成 99 条独立进程保护流及 39 条同进程配对复核。最初超过 1% 的 FLDLG2、CVTPD2PS 第二次确认分别为 +0.01%、+0.79%；FCOMP m64 与 FDIVR m64 的独立计时异常在配对中收敛到 +0.11%、+0.22%。39 条最终配对中位比变化范围为 −1.03%～+0.79%，未发现可重复超过 1% 的退化。控制副本也有布局/测量波动，微小负变化不作为确定加速。

| 保护流 | 相对原始基线耗时变化 |
|---|---:|
| 普通整数 ALU | +0.20% |
| 整数混合 | -0.35% |
| SSE 寄存器 | -0.31% |
| C5 内存 | -0.54% |
| RIP 立即数 | -0.31% |
| VEX SIB disp32 | -0.19% |
| EVEX 内存 | -0.43% |
| 整数/SSE/VEX/EVEX 混合 | -0.55% |
| 旧 F3+W1 分组 | +0.53% |
| CVTTPD2DQ | +0.19% |
| CVTPD2PS | +0.79% |

新增三个 libm 实例的最终 PNO/iced 耗时比分别为 FSUBR m64fp 2.92×、MOVUPD 加载 2.16×、VDIVSS 1.33×；MOVUPD 合成存储为 2.21×。本轮补齐覆盖并守住已有路径，尚未消除新形式的性能差距。

[完整报告](../../research/decoder/bench/libm-subr-mov-div-coverage-2026-11-04.json)。

## Core 分层重构契约

`pno_decode_core` 的目标是入口分派，不是新的通用解码器。分层如下：

| 层 | 职责 | 不得承担的职责 |
|---|---|---|
| 入口 | 判空、识别首字节编码族、解析既有 FS/REX 入口、选择族解析器 | 提前读取 ModRM/立即数，重新定义前缀优先级 |
| 编码族 | F3、66/CS、0F、单字节整数各自完成资格检查、读取和操作数构造 | 更新公共 decoder 的 cursor/IP，擅自把回退改成错误 |
| 成功提交 | 清除未使用操作数、写 vector 属性和公共头部 | 读取输入或进行任何可能失败的检查 |
| 公共事务 | 按编码族选择直接输出/暂存策略，成功后发布输出和 cursor/IP | 在失败或回退后发布部分结果 |

公共 core 保留三态返回：0 表示交回通用路径，负值为终止错误，正值为已完成的指令长度。
内部族解析器额外使用大于 15 的 `pno_simple_finish_t` 表示已完成输入检查、等待共享尾部提交；
已完整提交的结果携带 `PNO_SIMPLE_COMMITTED + len`，其数值范围与错误、回退和待提交类型分离；
调用方直接复用已经计算的长度，不重新读取事务 cursor 计算一次。
解析器按需通过 form/cc 标量输出参数传递结果，不构造完整指令中间对象；无关的模式、IP 和输出参数不进入族接口。
事务、指令输出、form/cc 结果槽是不同对象；提取后的解析器保留 `PNO_RESTRICT` 契约，
避免把局部结果写入误当作可能改写输入、前缀或操作码表的别名操作。
`restrict` 放在参数边界上；同一作用域的 `out/view` 是从 `dst_ptr` 派生的普通类型视图，
不再给这些局部别名重复附加 `restrict`。
每个调用点只接收该编码族实际可能返回的提交类型，再跳到共享尾部；不把所有成功结果
汇入第二次通用分派。已解析的前缀以只读指针传入，不能按值复制到族解析器的栈上。
入口保留不可变的起始地址，成功长度由该地址与最终 cursor 计算；提交器不重新读取可变事务中的 start。
FS/REX 入口先保留 rex/segment 标量，再为选中的 map 构造前缀对象；族解析器通过只读指针复用。
16/32 位模式在公共入口校验参数和 END 后独立分派；保持原有 IP 回绕与事务发布规则。

64 位 full 按原暂存资格分开编译：直接输出内核留在公共入口，需暂存的族进入
`pno_decode_staged64`。后者用常量 `pno_core_policy_t` 实例化各族事务；每个实例拥有
自己的结果对象，F3 的不透明扩展调用不再混入其他族的局部数据流。常量策略在内联时消除，
不是额外的逐指令分类元数据。Probe 和 16/32 位入口使用 `PNO_CORE_ANY`，保留既有检查路径。


入口沿用裸 NOP、F3、C5 VZEROALL、67 CALL、66/CS、FS/REX 与 opcode map 的原有资格和暂存要求。
专用化只省去公共入口已经确认的头部条件；ModRM、地址和立即数检查不前移。不合格的族仍返回 0 并重置 cursor 后回退。
既有裸 VEX/EVEX、F2、x87 扩展路径保留；不引入额外的入口分类元数据或查找表。
Probe 保持原来的向量回退路径，不擅自抹平 full/probe 在既有非法输入上的返回差异。

0F 按互斥 opcode 组路由到 rel32、NOP、GPR、SSE 搬运、SETcc、扩展加载解析器。
core 的 `flatten` 属性固定热路径寻址内联契约，避免新增编码族改变编译器预算后，
把 `pno_modrm_mem` 意外变成每条内存指令的额外调用；既有 noinline 扩展仍保持独立。

回退允许局部 `tx.cur` 前移；公共入口仍从 `fast_cur` 重置后调用通用路径。
普通直接输出必须完成全部可失败读取才写输出（内存带立即数路径通过 `pno_modrm_mem_tail` 在写入扁平内存字段前确认尾部预算并保留 15 字节错误优先级）；0F/F3 等既有暂存路径允许先写暂存，
但不得发布。MOVAPS 和 F3 的专用完整提交器是同一成功契约的实现，不再重复提交头部。

拆分使用静态内联函数和显式参数，不引入堆分配、全指令中间表示或额外 56 字节整结构复制。
`is_probe` 继续是编译期常量；探测不得写操作数。各族保留原有检查顺序，尤其是
15 字节上限、截断、非法前缀/ModRM 和地址/立即数读取之间的先后关系。

实施顺序：先抽出不可失败的成功提交原语，为独立族解析器提供终点；再拆前缀和
opcode map 入口；最后按编码形状拆单字节整数解析，使 core 仅保留路由。
每一阶段单独运行测试、固定 iced 差分、错误/回滚基线比较，以及 CPU7/CPU9 上
输出缓冲区相对 64 字节对齐基址偏移 0/8/32 的性能比较。输入位置不随偏移改变。
完整 libm 和既有保护流均是接受门槛，不能用提取目标流加速替代整流结果。
