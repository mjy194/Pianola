# pianola — x86-64 same-ISA DBT 二进制引擎研究笔记

> 时间：2026-09-03 ~ 2026-09-04
> 主题：自研 x86-64 user-mode DBT 的 decoder 选型、lift 原理、与 QEMU/iced 的对比方法论
> 所有数据均为本机实测（i9-185H, 22 核, Arch, gcc -O2 / rustc 1.90），方法可复现

## 命名（2026-09-04 定）

| 名字 | 角色 | 由来 |
|---|---|---|
| **pianola** | 引擎本体（仓库名） | 自动钢琴（1896）：读打孔纸卷（孔=比特）驱动真琴执行——历史上真实存在过的"二进制执行引擎"；1904 年同族复演钢琴已能录制+重放演奏（TTD 的机械祖先） |
| **pno** | CLI 二进制名 | piano 的乐谱正统缩写（pno.），kubectl 模式：仓库全名 + 短命令 |
| **amber** | TTD 录制回放层 | 琥珀封存演奏；同时代录音介质虫胶唱片字面就是琥珀色 |

> 一句话：*pianola 读卷执行，amber 落盘存证。* 琴键黑白即 1/0。

---

## 0. 背景与决策

目标：单宿主 user-mode DBT（x86-64 guest）。决策路线：

- **不复用现成库，自研 decoder + lifter + 瘦 IR**，以理解原理
- IR 参考主流自研路线（QEMU TCG / Valgrind VEX 都是自定义瘦 IR；FEX 用 LLVM 是例外）
- lazy flags 属于语义层（QEMU 的 `cc_op/cc_dst/cc_src`），不属于 IR
- QEMU `target/i386/tcg/` 作为**语义规格书**阅读（GPL，只读不抄）

---

## 1. Zydis vs QEMU 解码器方案对比（源码级）

| 维度 | Zydis (MIT) | QEMU decode-new (GPLv2+) |
|---|---|---|
| 两级结构 | prefix 收集 → filter-tree 遍历 | prefix 循环（手写 switch+goto）→ 扁平表查找 |
| 表结构 | `FILTERS_*[]` 树形节点（FILTER/DEFINITION） | `opcodes_root[256]` 扁平数组 + 函数指针链 |
| 输出 | 富语义 `ZydisDecodedInstruction`（v3.1 = 1504B） | 最小 `X86DecodedInsn`（3 槽 + gen 指针） |
| 耦合 | 独立库，任何后端可消费 | decode 完立即 `e.gen()` 发 TCG op，不可抽出 |
| 表生成 | Python 从指令库生成 .inc | decodetree.py 从 .decode 生成 C |

**结论**：架构同构（两级表驱动、代码生成），差异在输出模型（富/最小）与耦合度（解耦/融合）。QEMU 的 decoder 抽不出来（依赖 DisasContext/TCG/CPUState）。

## 2. 高性能解码库横评（disas-bench 复现）

原始数据 2021（i5-6600K, iced 作者）；本机 2026 复现，**排序完全一致**：

| 库 | decode-only | ns/insn | 口径 | 许可 |
|---|---|---|---|---|
| **iced 1.21** | **368 MB/s** | **11.4** | full（无 minimal 模式） | MIT |
| yaxpeax 0.2.2 | 288 | 14.6 | full | MIT/Apache |
| diStorm | 135 | 31 | full | BSD |
| udis86 | 128 | 33 | full | BSD-2 |
| Zydis v3.1 min | 127 | 33 | 唯一"跳过操作数"数据点 | MIT |
| XED 12.0 | 95 | 44 | full | Apache-2.0 |
| bddisasm | 89 | 47 | full | BSD |
| Zydis v3.1 full | 72 | 58 | full | MIT |

- decode+fmt：iced 147 MB/s 仍第一；Capstone 29（无 decode-only 模式，社区曾讨论用 Zydis 替其 x86 后端）
- 输入：xul.dll .text，**10,075,129 valid + 1,335 invalid 条，均长 3.79B**（iced 精确计数）
- FEX-emu 自研 decoder（`FEXCore/Source/Interface/Core/X86Tables/*.cpp`，MIT）是与我们场景最同构的参考（DBT 紧耦合前端）
- 复现工程问题记录：CMake 4.x 需 `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`；Capstone `CMP0048 OLD` 需删；yaxpeax-arch 需钉 `=0.0.5`；BeaEngine 链接路径带编译器名环境变量

## 3. 为什么 iced 快（perf 拆解）

每解码一条指令的机器码成本（cpu_core 事件，分母 30.23M 条）：

| | iced | Zydis-min | Zydis-full |
|---|---|---|---|
| 耗时 | 10.8 ns | 30.8 ns | 54.3 ns |
| 机器指令 | **110** | 574 | 1028 |
| 分支 | **15.5** | 94.5 | 202 |
| 输出写入 | **40 B** | 少量 | **1504 B**（≈23.5 cache line） |

**分解**：
- **引擎差异 ≈ 2.9×（主因）**：iced = `handlers_map0: [(fn, &handler); 256]` 一次索引跳进**单形态 handler**（`OpCodeHandler_Simple::decode` 每类一个函数，modrm 在 `decode_table2` 前置拆位）；Zydis = **通用树节点解释器循环**（`do { switch(node_type) FILTER_* }`，每层一次间接表加载 + switch + handler 调索引）。"解释"被 iced 移到了构建期
- **输出物化 ≈ 1.8×（次因）**：Zydis full 比 min 多 23.5ns 花在填 1.5KB 富语义结构
- Zydis IPC 反而更高（4.0 vs 2.2）——不是微架构利用问题，是干的活多
- **纠错记录**：曾误称"iced 11.5ns 是 minimal 口径"——实际 iced 只有 full decode（实证：`decode_out` 后寄存器/内存操作数全部解析完）

## 4. 空间/内存账（"空间换时间"证伪）

| | 磁盘 text+data | 运行 RSS 增量 | 每指令输出 |
|---|---|---|---|
| diStorm | 51 KB | +1.6 MB | — |
| udis86 | 135 KB | +1.5 MB | — |
| Zydis v3.1 | 298 KB | +1.8 MB | 1504 B |
| **iced (decoder-only)** | **~250 KB**（Rust 差分 589,795−339,163） | +2.4 MB | **40 B** |
| XED | **4.8 MB** | **+4.3 MB** | — |

- iced 与 Zydis 表体积同量级——单形态 handler 没有代码爆炸（handlers.rs 仅 618 行）；"紧凑表+解释器"省的空间被解释器代码吃回
- 每指令驻留差 **12~38×（iced 更省）**：100 万条解码结果 = 40MB vs 500MB(v4) / 1.4GB(v3.1)
- **XED 才是空间换时间的反例**：4.8MB 表换垫底速度；diStorm 51KB 比 XED 快 40% → "表大→快"不成立
- iced 的 40B 布局：`next_rip u64 + mem_displ u64 + flags1 u32 + immediate u32 + code + mem_base + mem_index + regs[4] + op_kinds[4] + scale + displ_size + len + pad`（≤4 槽操作数 + 判别式复用字段，手工 tagged union）

## 5. decoder 不是 DBT 热路径（实测收口）

- **摊薄**：block 解码一次执行 N 次；热循环（N=10⁶）decode 边际贡献 ≈ 0
- **占比**：QEMU 翻译阶段 perf profile——`tcg_optimize` 10.4%、`tcg_gen_code` 7.5%、`tcg_op_remove` 7.4%、lift（`tcg_gen_op*`）≈3%、decode（`translator_ldub`）1.8%。**优化+后端是大头**
- **自研验收线**：full decode 15–30 ns/insn（保守，iced 证明 full 可到 11.4）

## 6. lift 原理与 minilift（可运行教学实现）

管线：`字节 → DecodedInsn(iced式) → lifter(switch) → IROp[] → backend`

对应规则：寄存器→vreg；`[base+idx*scale+disp]`→地址计算 op + LD/ST（内存不动）；立即数→imm 字段；flags→**lazy 登记**（cc_kind/cc_v），jcc 时才物化 1 个 op；分支→物化+BRC，且为 block 边界。

minilift 实测同一循环 vs QEMU TCG（`-d in_asm,op`）逐行对照：
```
mov rcx,[rsp+rax+0x10]:  ADD t0=rsp+rax / ADD t0+=0x10 / LD64 rcx=[t0]
                          ↔ add_i64 loc2,rax,rsp / add_i64 loc2,loc2,$0x10 / qemu_ld_i64
add rax,rcx:              ADD rax=rax+rcx + 登记(0 op)
                          ↔ add_i64 + mov cc_dst/cc_src（2 op，global 写）
jne:                      SETNE0 t1=(rcx!=0) + BRC
                          ↔ movi cc_op,$0x23 + brcond cc_dst,ne + goto_tb×2/exit_tb×2
```

**实现踩坑记录**（都踩过并修掉）：jne 的 rel8 少减一字节 → 跳回 block 头死循环；BRC-on-true 的极性实际是 je（jne 需 `SETNE0`）；两个测试值落进同一 8 字节加载窗口；`vn()` 静态缓冲被单条 printf 多次调用别名（显示错乱误诊为 lifter bug）。

## 7. 三级性能对比阶梯

### L0 组件级（翻译吞吐）
- 前端：iced decode 11.4 + lift 机制 1.49（liftbench，8 种形式混合）≈ **13 ns/insn**
- QEMU 全翻译（decode+优化+codegen+cache）：**417 ns/insn**——直线法：200 万条无分支码执行一次，868ms − 34ms 启动 = 834ms ÷ 2M
- 翻译态 host 指令膨胀 ≈ **8500 host-insn/guest-insn**（17.1B − 0.017B 基线）
- QEMU profile 见 §5：我们的前端 ≈ 其翻译成本的 3%

### L1 解释器级（执行速度，同一 3 指令循环 × 1 亿）
| 引擎 | ns/guest-insn | 相对 native |
|---|---|---|
| native | 0.19 | 1× |
| qemu TCG JIT | ~0.5 | 2.5× |
| minispin IR 解释器 | 2.07 | 11× |

诚实脚注：此循环（4 次 op 派发/迭代、纯寄存器、flags 可预测）是解释器最友好形状；真实代码差距会拉开。TCG JIT 在简单 ALU 循环上也接近 native，分支/flags 密集才显开销。

### 交叉点模型
```
你:   13  + 2.07 × E     QEMU: 417 + 0.5 × E     （E = 每条指令平均执行次数）
→ E ≈ 257 交叉
```
- E=1（cold, ministr8 实测）：**~20–30ms vs 834ms → 快 ≈28×**（进程内 19.3ms = decode+lift 14.6 + 解释 4.7；正确性 rax/rbx/rcx 三方一致）
- E=10⁸（hot, spin 实测）：620ms vs 170ms → QEMU 快 3.6×
- 这解释了工业分层（V8 Ignition 等）：冷解释、热 JIT

### 对比公平性记录（自我纠偏）
- "13 vs 417 快 32×"：干的活不同（IR vs 可执行码），偏我们
- "28×"曾是从组件外推、被标成"实测"——后补真测
- 剩余偏向：QEMU 产物可复用（E>1 反转）、覆盖面（2 种形式 vs 全 ISA+runtime）、workload 对双方最优路径
- L2（端到端）需后端 + runtime，测法已备好（workloads/ 下）

## 8. 自研蓝图（设计规则汇总）

1. **decoder**：扁平函数指针表（256×map）+ 单形态 handler，代码生成或"代码即表"皆可；输出 64–128B 定长结构（寄存器 u8 枚举、内存四元组按值内联），语义按需查表（Code 枚举索引静态数组，学 iced 的"输出薄、查表厚"）；回归用 iced 的 `DecoderTest64.txt`（43,618 条，MIT）
2. **表预算**：几百 KB 量级，不是约束；别学 XED 的巨型语义查找表
3. **IR**：POD struct 数组、vreg 索引、非 SSA、~50–100 ops 起步（mov/ld/st/alu/br/call/ret 先行）
4. **lift**：显式读 struct 槽位（两层可独立测试）；lazy flags 学 QEMU（`prepare_update2_cc` + `cc_op_live_[]` 为范本）；block 终止状态机照搬 `DISAS_*`；冷门指令 `call helper` 降级；每条指令前 `insn_start(pc)`
5. **后端**：最后写；把 `exec()` 的 case 换成往可执行页写机器码即是雏形
6. **开发顺序**：decoder（向量回归）→ lifter（对拍 `qemu -d op`）→ IR 解释器（native 对拍，宿主即 x86 是天然 oracle）→ backend
7. **测量技巧沉淀**：直线码执行一次 = 隔离翻译成本；perf stat 机器码计数分解引擎成本；Rust 二进制差分量净体积；`-d in_asm,op` 取 lifter 参考

## 9. 资产清单（本目录）

```
decoder/         §1–§5 相关
├── iced/        参考源码 @8cfc5f57（bench 锁定版），含黄金测试向量 DecoderTest64.txt
├── iced-check/  iced decode_out 操作数实证 + 指令计数器 + probe/dump（cargo）
├── pno_cover.c  差分覆盖率探针：以 iced 指令边界为基准测 pianola 覆盖率
├── zybench.c    Zydis 解码吞吐（full/MINIMAL/合成流）
├── zysize.c     Zydis v3.1 结构体 sizeof（1504B 实证）
└── zysize4.c    Zydis v4 结构体 sizeof（328+80×N）
lift/            §6–§7 相关：minilift（教学 demo）/ minispin（L1）/ ministr8（L0 cold）/ liftbench（lift 机制成本）/ dbg
backend/         §7.5–7.6：minijit + minisfi（SFI 掩码） — IR→x86-64 发射器（60B 机器码；vreg 块入口装载/出口写回；SETNE0+BRC 融合窥孔；jne rel32 回填；mmap 可执行页）。实测: 解释器 620ms → JIT 11ms（56×），TSC 验证与同形状 native 循环逐周期一致（34.4M vs 34–38M ticks）
tools/           通用测量：rssrun（峰值 RSS 包装器）/ cbl（C 基线，体积差分）
workloads/       t.S（TCG dump）/ spin.S（热）/ straight.S（冷）/ bigcode.c + qemu-tcg-dump.txt（lifter 对拍参考）
```

### 7.5 L1.5：minijit（首个后端，2026-09-04 补）
- 同 spin 程序：解释器 620ms → JIT 生成代码 11ms（**56×**），rax=300M 正确
- 生成物 = 60 字节：prologue（push r15 / 装载 v0,v1）+ 循环体（`add rax,3; add rcx,-1; cmp rcx,0; jne`，jne rel32 回填到 op 偏移）+ epilogue（写回 / pop / ret）
- 关键设计已含：vreg 状态帧（块间以此为准）、发射期窥孔（SETNE0+BRC→cmp+jne）、分支目标回填表
- 测量插曲：JIT 数字一度看似低于 1c/迭代物理下限，TSC 双裁决证实 = CPU 对该循环形状的微架构行为（同形状 native 同样快 2×），JIT 产物与 native 逐周期一致——记录为方法论案例：**反常数字先找同形状 native 对照，再下结论**

### 7.6 SFI 最小实现（backend/minisfi.c）
- 布局：64MB 沙箱 mmap 于 0x4000000000（2ⁿ 对齐），引擎/状态帧/code cache 在外
- 发射：`emit_load/emit_store` 单漏斗插 `mov r11,addr; and r11,0x3FFFFFF`（1 条/访存；r14 常驻沙箱基址）
- **安全实测**：guest 构造指向引擎变量 g_marker 的地址写入——无掩码=直接改写（逃逸）；掩码=引擎完好、写入钳入沙箱
- **开销实测**：访存循环 1 亿迭代 21.1ms(无) vs 20.6ms(有)——掩码被访存延迟完全吸收，≈0
- 已知免费项：RIP 相对/绝对地址翻译期静态钳制；4GB 沙箱可用 32 位零扩展妙招（`mov %edi,%edi`）
- **调试教训**：SIB 字节 index 字段在 bits 5:3，左移错成 2 位→索引进了 rcx→循环计数 100M 越沙箱 guard 段错误。症状链：si_addr = sandbox+100,000,000 精确指向常量——**故障地址里出现"眼熟的常量"= 索引寄存器错了**，两小时黑盒排查最终一行 sed 修复

## 9.5 Decoder 覆盖率基线（2026-10-16 实测）

工具：`iced_check dump`（权威指令边界）+ `pno_cover`（pianola 差分）。
样本：`/usr/lib/libc.so.6` `.text`（0x243c0, 0x179cf9），363,434 条指令。

| 指标 | 数值（Intel 分类批次） | 前值（bit atomic/system 第3批） |
|---|---:|---:|
| 解码成功且长度一致 | **338,375（93.10%）** | 338,143（93.04%） |
| 未支持（`PNO_DEC_UNSUPPORTED`） | **25,059（6.90%）** | 25,291（6.96%） |
| 判为非法（`PNO_DEC_INVALID`） | **0** | 0 |
| **长度不一致（串位）** | **0** | **0** |
| 字节覆盖率 | **92.06%**（1,424,600 / 1,547,513 B） | 91.98% |

本批新增 MOVBE、JCXZ 族、PAUSE 与 VEX-BMI1/BMI2 标量形式；成功多解码 **232**
条真实 libc 指令，长度不一致仍为 **0**。

剩余最高频仍是 SIMD/SSE/AVX（Movdqa 2,151、Movaps 1,693、Movups 1,413、Movdqu
1,372、Vmovdqu 1,302、Vpcmpeqb 1,094、Vpmovmskb 1,010、Pcmpeqb 952），另有 x87
418、串操作 28、以及 Pcmpistri/Xtest/Rdsspq 等少数杂项。

## 9.6 Decoder 吞吐基线（2026-10-16 实测）

工具：`research/decoder/pno_bench.c`（pianola）+ `zybench.c` 同形循环的 iced 对照。
口径：单遍 full decode（含操作数），`taskset -c 2`，取 15 次最优，Release `-O3`。

| 输入 | pno | iced 1.21 | 比值 |
|---|---:|---:|---:|
| libc `.text` 1.5 MB（混合，含 6.9% 未支持） | 20.2 ns/insn | 12.8 ns/insn | 1.6× |
| 合成混合流 32 MB（ALU/MOV/LEA/shift/jcc/VEX-BMI） | 20.6 ns/insn | 13.5 ns/insn | 1.5× |
| `01 c0` × 16M（短指令） | 15.4 ns/insn | 4.7 ns/insn | 3.3× |
| `90` × 16M（NOP） | 9.7 ns/insn | 3.9 ns/insn | 2.5× |

**结论**：落在 §5 定的验收线（full decode 15–30 ns/insn）内。

host 指令数分解（perf stat，16M 条输入）：

| 输入 | pno host-insn/guest-insn | iced |
|---|---:|---:|
| `01 c0`（2 字节 ModRM） | 268 | 104 |
| `90`（1 字节无 ModRM） | 180 | 89 |

差距在**指令数**（2.6×）而非 IPC。逐项实验（每项单独构建 + 计数）：

| 实验 | short | nop |
|---|---:|---:|
| 基线 `-O3` | 268 | 179 |
| + `always_inline` `pno_modrm_rm` | 257 | 182 |
| + 内联全部 tx 读取/宽度助手 | 256 | 184 |
| 直写 `out`（去 tmp 拷贝，违反回滚契约的上界） | 253 | 181 |
| `-march=native` | 262 | 172 |

单项收益都在 ±5% 以内且互有抵消，**没有单点瓶颈**：成本摊在「前缀收集 per-byte
分支 + form 选择 + ModRM/SIB 解析 + 尾部 MEM 修补扫描 + 112 B 输出结构体构造」
五处。要接近 iced 需要结构性改动（合并 form 选择与操作数填充、把前缀收集改为位
掩码判定、按需构造操作数），属于独立工作项，不在本批范围。

**构建标志是最大单项**：默认无 `-O` 时同一份代码 **59.2 ns/insn**，比 `-O3` 慢
**2.9×**。已在 `CMakeLists.txt` 里把未指定时的 `CMAKE_BUILD_TYPE` 默认设为
Release（显式 `-DCMAKE_BUILD_TYPE=Debug` 仍可覆盖）。

## 10. 待办（L2 及之后）

- [ ] 自研 decoder 首张 256 项表 + Group 二级表，DecoderTest64 子集回归
- [ ] 瘦 IR 定稿（op 集合枚举）
- [ ] lifter 对拍框架（批量 `-d op` 解析 + 语义比对）
- [ ] IR 解释器跑通 ELF + 最小 syscall runtime
- [ ] backend（x86-64 host 先行：I_ADD→add 等 1:1 发射）
- [ ] L2 端到端：workloads/ 四件套 + 内存/分支密集型补测 vs qemu-x86_64

### 9.6.1 未做的结构性优化（待独立工作项）

按实验数据，要把短指令流从 15.4 ns/insn 拉向 iced 的 4.7，需要的是结构改动而非
局部内联：

1. **合并 form 选择与操作数填充**：当前是「查表选 form → switch(kind) → 再按 form
   分派填操作数」两段式，同一条指令的 kind 与 form 各判一次。
2. **前缀收集改位掩码判定**：`pno_collect_pfx` 对每个字节跑一次 `switch` + `continue`，
   无前缀路径也要付一轮循环开销；可先做「首字节是否前缀」的快速判定。
3. **操作数按需构造**：当前无条件构造 `pno_opd_t[4]`（112 B 输出），而绝大多数指令
   只用 2 个槽。
4. **尾部 MEM 修补扫描**：`finish:` 无条件扫 4 个操作数找 RIP/EIP 相对，可用
   「本次是否产生 MEM」标志跳过。

每项独立可测；建议在有端到端 workload 基线后按收益排序做，而不是现在凭直觉动手。
