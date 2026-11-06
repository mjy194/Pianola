# 当前状态与后续范围

## 当前 baseline

<!-- BEGIN current decode coverage summary -->
截至 2026-11-04，完成 FSUBR m64fp、MOVUPD 加载/存储和 VEX VDIVSS。
vector form 为 349，发射器 86；libm 全部支持 143,370/143,370 个实例，未支持 0 个；libc/bash/ls 未支持数 0/0/3。
固定 libm 语料缺口已清零，完整 ISA 仍需继续补齐；ls 剩余 PACKUSWB×2、PSRLD imm×1。见[最新报告](../../research/decoder/bench/libm-subr-mov-div-coverage-2026-11-04.json)；以下历史批次数量和缺口为当时快照。
<!-- END current decode coverage summary -->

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

2026-10-23 补齐 libm 的高频标量浮点和标量 FMA：VEX `VMULSD`、`VADDSD`、`VDIVSD`、`VCOMISD`、`VMOVSD xmm,m64`，legacy `CVTSD2SS` / `SQRTSD`；FMA3 `VFMADD{132,213,231}SD`、`VFMSUB{132,213,231}SD`、`VFNMADD{132,213,231}SD` 和 `VFMADD213SS`；FMA4 `VFMADDSD`、`VFMSUBSD`、`VFNMADDSD`、`VFMADDSS` 的两个 W 操作数顺序。共增加 25 个 form；相同 libm 样本的未支持指令从 6,670 降到 1,453（按出现次数统计，不代表 ISA 覆盖率）。本轮没有扩展对应 EVEX 形式、其余单精度形式或 packed FMA。

随后按频率补齐 VXORPD（VEX XMM/YMM）、FSUB 两种寄存器方向、FDIVRP，共新增三个 form，libm 未支持数进一步降至 973。下一批主要缺口为 VSTMXCSR/VLDMXCSR（各 48 次）、FSQRT（45）、VUCOMISD（41）、VCMPSD/VBLENDVPD（各 40）；FSUB 内存形式仍未补齐。

下一批已完成 VSTMXCSR/VLDMXCSR、FSQRT、VUCOMISD（四个 form），libm 未支持数降至 791。当前主要剩余缺口为 VCMPSD/VBLENDVPD（各 40 次）、ANDNPD（37）、VCVTTSD2SI r32（34）、UNPCKLPD（33）；标量比较及转换还未全面覆盖。

随后已补齐 VCMPSD、VBLENDVPD、ANDNPD、VCVTTSD2SI、CVTTSD2SI、VCVTSI2SD、VCVTSD2SS、VCVTSS2SD 的本轮高频形式，共 11 个 form；libm 未支持数降至 535。新增 VEX 整数转换的 W1 在非 64 位模式仍为 UNSUPPORTED。当前主要缺口转为 UNPCKLPD（33）、SQRTSS（31）、FRNDINT/CMPSD（各 30）、FPATAN（27）等。

随后按频率补齐 UNPCKLPD（33）、SQRTSS（31）、FRNDINT（30）、CMPSD（30）、FPATAN（27），新增五个 legacy form；libm 未支持数降至 384，覆盖 142,986 / 143,370 个实例。发射器仍为 75、分派表仍为 34，代码段不增长，只读数据增加 232 B。当前高频缺口为 VXORPS（24）、FSUBR ST0/STi（22）、FCMOVNE 与 FSUB m32fp（各 17）、FNCLEX（16）；该覆盖统计不代表完整 ISA 支持，之前非 64 位模式 VEX 整数转换 W1 的限制仍保留。

随后补齐 VXORPS（VEX XMM/YMM）、FSUBR 两种寄存器方向、FCMOVNE、FSUB m32fp、FNCLEX，共五个 form。libm 未支持数降至 281（143,089 / 143,370 已支持），ls 降至 46；公共代码及发射器未增长，只读数据增加 200 B。下一批高频缺口为 FADD m32fp 与 MULPD（各 15）、FISTP m32int、ADDPD、VADDSS（各 11）。FSUBR 内存、FSUB m64fp、EVEX VXORPS 本轮未扩展。

随后补齐 FADD m32fp、MULPD、FISTP m32int、ADDPD、VADDSS，共五个 form，libm 未支持数降至218（143,152 / 143,370已支持），ls降至37。发射器仍75，代码段不增长，只读数据增加200 B；VADDSS的W1/L1在三种模式均保持标量128位。当前高频缺口为Fistp_m64int（9）、Andnps_xmm_xmmm128（9）、Unpcklps_xmm_xmmm128（9）、Movlps_m64_xmm（9）、Fyl2xp1（8）。本轮仅Decode，内存其他宽度及VEX/EVEX兄弟形式仍有缺口。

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

### 2026-10-24：FISTP m64int / ANDNPS / UNPCKLPS / MOVLPS store / FYL2XP1

补齐FISTP m64int、ANDNPS、UNPCKLPS、MOVLPS内存存储和FYL2XP1，共五个form、
44个libm实例。libm未支持数降至174（143,196 / 143,370已支持），ls降至31，
libc/bash仍0/1。修复MOVHLPS误接受未实现MOVLPS load的既有错误，仍保持原有
读取错误顺序和失败回滚。发射器75不变，代码+16 B、只读数据+264 B。

当前高频缺口为Cmpss_xmm_xmmm32_imm8（8）、Fcmovnbe_st0_sti（8）、VEX_Vmulpd_xmm_xmm_xmmm128（8）、Fsubr_m32fp（7）、Fcomp_m64fp（7）。本轮仅Decode；MOVLPS load、FISTP m16及其他兄弟形式
仍未补齐。每步测试与iced差分、性能验证及累计结果见
[本轮报告](../../research/decoder/bench/libm-store-coverage-2026-10-24.json)。

### 2026-10-24：CMPSS / FCMOVNBE / VMULPD / FSUBR m32fp / FCOMP m64fp

按8/8/8/7/7频率补齐 CMPSS、FCMOVNBE、VMULPD、FSUBR m32fp、FCOMP m64fp，
共五个 form、38 个 libm 实例。libm 未支持数174→136（143,234/143,370 已支持）；
libc/bash/ls 保持0/1/31。VMULPD 支持 VEX XMM/YMM；本次真实 libm 计时仅含 XMM。
vector form 290→295，发射器 75；
`.text` 和 `.pno_decode_ext` 大小不变，只读数据 +200 B。

当前高频缺口为 VEX_Vmulss_xmm_xmm_xmmm32（7）、Fsub_m64fp（6）、Fadd_m64fp（6）、VEX_Vcomiss_xmm_xmmm32（6）、VEX_Vunpcklpd_xmm_xmm_xmmm128（6）。本轮只扩展 Decode，VCMPSS/CMPPS、EVEX VMULPD、
FSUBR m64fp、FCOMP m32fp/寄存器及其他未列出的相邻形式仍未补齐。
每步测试、iced 差分和性能对比，以及42组累计独立计时、22组同进程配对和
异常复测证据见[本轮报告](../../research/decoder/bench/libm-cmp-coverage-2026-10-24.json)。

### 2026-10-24：VMULSS / FSUB m64fp / FADD m64fp / VCOMISS / VUNPCKLPD

按7/6/6/6/6频率补齐 VMULSS、FSUB m64fp、FADD m64fp、VCOMISS、VUNPCKLPD，
共五个 form、31个 libm 实例。libm 未支持数136→105（143,265/143,370已支持）；
libc/bash/ls 保持0/1/31。VUNPCKLPD 支持 XMM/YMM；VUNPCKLPD 真实 libm 流含 XMM 6条、YMM 0条，不能据此推断样本中缺失宽度的性能。
vector form 295→300，发射器 75；
`.text` 和 `.pno_decode_ext` 大小不变，只读数据 +200 B。

当前高频缺口为 VEX_Vfmadd132pd_xmm_xmm_xmmm128（6）、F2xm1（5）、Mov_r8_imm8（5）、Unpckhpd_xmm_xmmm128（5）、Fdivr_st0_sti（4）。本轮仅扩展 Decode，未增加 Lift 或其他未列出的邻接形式。
每步测试、iced 差分和性能对比、48组累计独立计时、
28组同进程配对及异常复测见
[本轮报告](../../research/decoder/bench/libm-mul-coverage-2026-10-24.json)。

## 2026-10-25：VFMADD132PD / F2XM1 / MOV r8, imm8 / UNPCKHPD / FDIVR ST0, ST(i)

按 libm 出现频率 6/5/5/5/4 逐项补齐，新增四个 vector/FPU form 和一个基础整数 form；vector form 300→304，发射器75→78，分派表34、分组19保持不变。libm 未支持数105→99→94→89→84→80，最终143,290/143,370已支持；libc/bash/ls未支持数保持0/1/31。基线为上一批完成后的工作区快照，不是 Git HEAD。

VFMADD132PD覆盖VEX.W1的XMM/YMM寄存器和内存形式，W0 packed-single及EVEX兄弟形式不在本次范围；性能语料只有6个XMM实例，YMM只做正确性验证。MOV B0–B7覆盖三种模式、AH–BH、REX低字节寄存器和REX.B扩展，66不改变立即数字节数；保留已有通用整数的REP策略，F2/F3前缀MOV仍为UNSUPPORTED。FDIVR仅新增D8 /7的ST0,ST(i)，DC反向形式和内存形式仍未实现。

代码体积相对基线：.text +48 B，.pno_decode_ext +1786 B，合计+1834 B；.rodata +232 B。VFMADD132PD复用现有发射器。三个新legacy发射器隔离在扩展段，避免把LOCK检查加入旧热点。F2XM1删去不可达内存解析后只增加63 B。MOV首版直接加入大switch使.text增加800 B，并在最终累计检查中确认慢整数混合流约9–11%退化；switch内调用小函数的试验体积更大，亦舍弃。最终在原大switch之前单独分流MOV，解析、LOCK校验、操作数构造和收尾都在扩展函数完成；公共.text增量降至48 B，原慢整数switch不再增加case。

最终37组配对的after/before范围-0.86%～+1.39%；基线副本control范围-1.43%～+0.99%。关键路径：普通整数-0.02%、SSE寄存器-0.23%、C5+0.30%、RIP-0.29%、SIB+disp32-0.05%、整数/SSE/向量混合流+0.47%、慢整数混合流+0.91%。

上一批保护项：vmulss-0.59%、fsub64+0.14%、fadd64+0.16%、vcomiss-0.04%、vunpcklpd+0.28%。

主配对中超过1%的packed_x87、vxorps_x87和cmp_float均追加独立/配对复测；复测after/control分别为packed_x87 +0.16%/-0.10%、vxorps_x87 +1.18%/+1.30%、cmp_float +0.97%/+0.92%，残余变化与基线副本偏差相近。

慢整数首版独立/配对约+9–11%的退化已消除。最终独立对比+0.54%，主配对+0.91%（control +0.35%）；方向互换后旧版相对新版仍为+0.63%（control +0.55%），相同新版的A/A为+0.10%（control +0.14%）。这些结果不支持把残余差异稳定归因于新版；位置/布局和运行波动有影响，但不能据此宣称绝对零退化。保护流未发现稳定的版本退化证据。

下一批高频缺口：Fcmovnu_st0_sti（4）、Fprem（4）、Fyl2x（4）、VEX_Vucomiss_xmm_xmmm32（4）、Fnstsw_m2byte（3）。

[完整性能和验证报告](../../research/decoder/bench/libm-next-coverage-2026-10-25.json)。

## 2026-10-25：FCMOVNU / FPREM / FYL2X / VUCOMISS / FNSTSW m16

按 libm 出现频率4/4/4/4/3逐项补齐，新增5个form、19个实例。libm未支持数80→76→72→68→64→61，最终143,309/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 304→309，发射器78→79，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

FCMOVNU复用FDIVR的ST0、ST(i)输出形状；FPREM和FYL2X复用F2XM1的固定编码无操作数形状。VUCOMISS复用VCOMISD的保留vvvv校验和寄存器/内存解析，支持C5/C4、WIG/LIG、固定128位向量宽度。FNSTSW m16为DD /7内存形式，使用独立扩展段发射器；既有DF E0的AX形式保持不变，两个form在差分中分别匹配Fnstsw_m2byte和Fnstsw_AX。此轮仅扩展Decode。

代码体积相对基线：.text +0 B，.pno_decode_ext +1006 B，合计+1006 B；.rodata +200 B。前四项复用已有发射器；新增内存发射器的全部可失败解析位于输出写入之前。

最终59组原始基线/最终版本独立计时及同进程配对均完成。主配对after/before范围-1.11%～+1.30%，基线副本control范围-1.43%～+1.78%。关键路径：普通整数-0.76%、SSE寄存器-0.66%、C5 -0.20%、RIP +0.12%、VEX内存+0.04%、SIB+disp32 -0.17%、整数/SSE/向量混合流-0.75%、慢整数-0.38%、BMI约0.00%。上一批保护项VFMADD132PD +0.07%、F2XM1约0.00%、MOV r8,imm8 -0.01%、UNPCKHPD -0.21%、FDIVR -0.02%。

VCOMISS是主配对唯一超过+1%的项目：after +1.30%、control +1.78%；追加独立复测+1.4%，配对复测+0.49%、control +2.04%。交换版本位置后，旧版相对新版仍慢+0.23%（control +1.26%）；相同新版A/A为-0.22%（control -0.12%）。这些结果显示位置/布局和运行波动影响，未发现稳定归因于新版的退化证据，不能宣称所有布局下绝对零退化。

前四步只新增表项，现有发射器复用；最终仅新增FNSTSW内存发射器。现有函数地址和大小保持不变，机器码变化限于四个函数中的form编号、数量上限及相应表偏移，没有增加公共入口指令或移动后续向量代码。所有逐步超2%的独立计时异常均追加复测和配对检查，详细原始样本保存在JSON。

下一批高频缺口：Fxtract（3）、Fldln2（3）、Ffreep_sti（3）、Maxsd_xmm_xmmm64（3）、VEX_Vmovddup_xmm_xmmm64（3）。

[完整性能和验证报告](../../research/decoder/bench/libm-status-coverage-2026-10-25.json)。

## 2026-10-25：FXTRACT / FLDLN2 / FFREEP / MAXSD / VMOVDDUP

按libm出现频率3/3/3/3/3逐项补齐，新增5个form、15个实例。libm未支持数61→58→55→52→49→46，最终143,324/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 309→314，发射器79→80，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

FXTRACT、FLDLN2复用带LOCK校验的固定x87无操作数发射器。FFREEP为DF /0寄存器形式，独立小发射器输出ST(i)，不隐式添加ST0。MAXSD为F2 0F 5F，复用UNPCKHPD的校验和寄存器/内存形状；固定128位向量宽度，内存数据宽度由MAXSD操作标识为64位。VMOVDDUP复用VCOMISD的保留vvvv校验及操作数形状，但保留动态向量宽度：XMM形式读取xmm/m64，YMM形式读取ymm/m256，WIG。性能语料仅有3个XMM实例；YMM通过golden和iced矩阵验证。legacy MOVDDUP、EVEX VMOVDDUP及MAXPD/MAXPS/MAXSS未在本轮增加。此轮仅扩展Decode。

代码体积相对基线：.text +0 B，.pno_decode_ext +82 B，合计+82 B；.rodata +200 B。四项复用现有发射器，只有FFREEP增加扩展段函数。保持所有可失败解析及校验先于输出写入。

最终64组原始基线/最终版本独立计时及同进程配对均完成。主配对after/before范围-0.83%～+0.40%，基线副本control范围-0.83%～+1.52%。关键路径：普通整数-0.01%、整数混合流+0.09%、SSE寄存器-0.66%、C5约0.00%、RIP -0.09%、VEX内存-0.10%、SIB+disp32 -0.21%、整数/SSE/向量混合流+0.40%、慢整数+0.06%、BMI +0.06%。

上一批保护项FCMOVNU -0.05%、FPREM约0.00%、FYL2X +0.06%、VUCOMISS -0.05%、FNSTSW m16 +0.04%。未发现稳定的版本退化证据，但不能据此承诺所有布局下绝对零退化。

累计独立首轮异常为scalar_mix +4.92%、无基址SIB +6.50%、MOV r8,imm8 +2.67%；额外独立复测分别为-0.3%、-1.6%、-6.9%，追加配对分别为-0.38%、-0.11%、+0.02%（control -0.44%、-0.05%、+0.07%），未复现首轮变慢。负值不作为本轮提速结论，保留原始波动样本。每个步骤独立计时超过+2%的异常也均追加独立复测和同进程配对。

现有函数地址和大小保持不变，四个已有函数的机器码变化仅为form编号、数量上限和对应表偏移常量，没有增加公共入口指令或移动后续向量代码。新增FFREEP发射器隔离在扩展段；其余四项复用现有发射器。

下一批高频缺口：VEX_Vfmadd213pd_xmm_xmm_xmmm128（3）、VEX_Vcvtpd2ps_xmm_xmmm128（3）、VEX_Vextractps_rm32_xmm_imm8（3）、Fcmovbe_st0_sti（2）、Fldl2e（2）。

[完整性能和验证报告](../../research/decoder/bench/libm-extract-coverage-2026-10-25.json)。

## 2026-10-25：VFMADD213PD / VCVTPD2PS / VEXTRACTPS / FCMOVBE / FLDL2E

按libm出现频率3/3/3/2/2逐项补齐，新增6个form、13个实例。libm未支持数46→43→40→37→35→33，最终143,337/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 314→320，发射器80→81，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

VFMADD213PD覆盖VEX.W1的XMM/YMM寄存器和内存形式，复用已有FMA发射器；W0 packed-single及EVEX形式不在本轮范围。VCVTPD2PS支持C5/C4、WIG、L0/L1，复用保留vvvv校验的比较形状；其vec_width记录源/编码宽度128或256，目标始终XMM（128位）。差分同时约束源宽度和目标XMM，不能把vec_width一律解释成所有操作数的位宽。

VEXTRACTPS分为MG32和MG64两个静态form：W0支持16/32/64位模式，W1支持64位模式；沿用已有混合GPR/向量转换策略，W1在16/32位模式返回UNSUPPORTED，专门测试确认回滚。静态width为寄存器目标的32/64位宽，内存目标始终m32，向量源始终XMM。L必须为0且vvvv保留；这些检查先于内存/立即数读取，W1非64位的范围检查在编码合法性检查之后。保留完整imm8，RIP修正使用包含立即数的最终长度。独立扩展发射器在全部可失败读取完成后才写输出。

FCMOVBE为DA /2寄存器形式，复用带LOCK拒绝的ST0、ST(i)形状；FLDL2E精确匹配D9 EA，复用固定x87无操作数形状。此轮仅扩展Decode，不新增Lift。真实计时中的FMA、VCVTPD2PS仅含XMM源，VEXTRACTPS仅含W0；YMM和W1范围由golden及iced矩阵验证。

代码体积相对基线：.text +0 B，.pno_decode_ext +1434 B，合计+1434 B；.rodata +304 B。四项复用现有发射器，只有VEXTRACTPS新增发射器。

最终版本与本轮原始基线比较，69条保护流的同进程before/after/control配对中，after中位变化范围为−1.94%至+0.48%，未观察到可复现的保护路径退化。上一批FXTRACT、FLDLN2、FFREEP、MAXSD、VMOVDDUP的配对变化依次为−0.05%、+0.03%、+0.19%、−0.04%、+0.04%。逐项独立计时中的异常均进行了独立重测及基线副本配对；最终独立计时超过+2%的SSE内存、整数/向量内存混合流、FDIVR、FXTRACT、FLDLN2另行复查，独立重测分别为+1.3%、+1.9%、+0.8%、−3.0%、+1.3%，配对复查分别为−0.06%、−0.05%、−0.20%、+0.04%、−0.04%。独立进程仍有布局/运行波动，不能据单轮数值宣称严格零退化。

已有函数的地址、大小及静态指令条数均保持不变。VEXTRACTPS新增1434字节扩展发射器，使.rodata起址后移4096字节；23个已有函数的字节变化仅包含142处RIP相对数据寻址位移和4处form/数量常量，没有新增旧路径指令或栈访问。.text增量0字节，.pno_decode_ext增量1434字节，.rodata增量304字节。新增指令真实libm实例的PNO/iced中位耗时比约1.33×、1.29×、1.35×、2.51×、2.75×，本轮补齐能力，并未消除新路径与iced的性能差距。

下一批高频缺口：Fdivr_sti_st0（2）、Fldlg2（2）、Fdiv_m64fp（2）、Minsd_xmm_xmmm64（2）、Maxss_xmm_xmmm32（2）。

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

下一批缺口：Cvtdq2pd_xmm_xmmm64（2）、Cvttpd2dq_xmm_xmmm128（2）、VEX_Vpermilpd_xmm_xmmm128_imm8（2）、VEX_Vunpckhpd_xmm_xmm_xmmm128（2）、Cvtpd2ps_xmm_xmmm128（2）。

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

下一批缺口：Fdivr_m32fp（1）、Fldl2t（1）、Fdivr_m64fp（1）、Fucompp（1）、Fprem1（1）。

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

下一批缺口：Fcompp（1）、Cvtsd2si_r64_xmmm64（1）、Addps_xmm_xmmm128（1）、Minss_xmm_xmmm32（1）、Cvtss2si_r64_xmmm32（1）。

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

下一批缺口：Fsubr_m64fp（1）、Movupd_xmm_xmmm128（1）、VEX_Vdivss_xmm_xmm_xmmm32（1）。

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

固定 libm 样本的缺口已清零；后续可扩展其他语料和 ISA 形式。

[完整报告](../../research/decoder/bench/libm-subr-mov-div-coverage-2026-11-04.json)。
