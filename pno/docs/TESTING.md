# Decode 测试门禁

本文说明 Decode 阶段的测试体系、数据来源和扩展方式。

## 目标

门禁必须能回答两个问题：

1. 已声明支持的编码族，语义是否与真实 x86 一致；
2. 未声明支持的编码，是否被明确拒绝，而不是被猜错。

## 分层

```text
tests/dec_test.c            驱动：执行所有 suite，附加事务性检查
tests/dec_test_framework.h  用例数据结构 + 通用断言器
tests/dec_test_cases.h      正交用例表（表驱动）
```

### 表驱动

每条用例是 `pno_test_case_t`：输入字节、代码模式、起始 IP、期望返回码、期望
form / 条件码 / lock，以及要校验的操作数（寄存器、内存、立即数、相对目标）。
`pno_test_run_suite()` 负责执行与断言，失败时打印用例名、输入字节和期望/实际值。

新增用例只需在 `dec_test_cases.h` 的表里加一行，不需要写新的测试逻辑。

### 正交覆盖

用例按编码空间的正交轴组织，而不是逐条罗列指令：

| suite | 覆盖 |
|---|---|
| `reg_width_rex` | 16/32/64 操作数宽度、REX.W/R/B、8 位高寄存器与 SPL |
| `addr16` | 16 位寻址 8 种基址/变址组合、disp8/disp16、负位移 |
| `addr32_64` | SIB 无 base / 无 index、scale、绝对 disp32、`67` 地址宽度覆盖 |
| `ip_relative` | RIP 相对、`67` 下的 EIP 相对及 32 位截断、跨 2^64 回绕 |
| `immediates` | imm16/imm32/imm64、零扩展、符号扩展、`83` 组 imm8 |
| `relative` | rel8/rel16/rel32、`66` 覆盖、16/32 位 IP 回绕 |
| `stack_width` | PUSH/POP 在三种模式及 `66` 覆盖下的宽度 |
| `negative` | 未支持 opcode、非法编码、截断 |

驱动另外包含三项非表驱动检查：逐字节截断回滚、连续解码 cursor 推进、非法
代码模式拒绝。

## 权威来源

期望值不是手工推断，而是由 iced-x86 1.21 生成：

```sh
printf '64 8B0500000000 1000\n64 678B0578563412 1000\n' \
  | research/decoder/iced-check/target/release/iced_check probe
```

`iced_check probe` 从 stdin 读取 `<bitness> <hexbytes> [ip]`，输出该字节序列的
规范化解码结果（长度、code、每个操作数的 kind 与内容）。新增用例时用该命令
确认期望值，再写入 `dec_test_cases.h`。

## 运行

```sh
cmake -S proj/pno -B proj/pno/build -DPNO_BUILD_TESTS=ON
cmake --build proj/pno/build --target pianola_dec_test
ctest --test-dir proj/pno/build -R pianola.dec --output-on-failure
```

## 后续

- 从 `research/decoder/iced/src/UnitTests/Intel/Decoder/DecoderTest{16,32,64}.txt`
  抽取已支持指令族的黄金向量，自动生成 `dec_test_cases.h` 的补充表；
- 增加真实二进制差分门禁：用 `pnocheck` 与 `iced_check dump` 对同一份 `.text`
  逐条比对解码长度，防止串位。
