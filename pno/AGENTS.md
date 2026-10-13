# AGENTS.md

## 项目身份

Pianola 是 C 实现的 x86-64 二进制翻译 / 执行引擎，公共符号前缀为 `pno_`。

当前工作范围是：

```text
guest bytes -> Decode -> Lift -> IR
```

具体设计拆分在以下文档：

- [架构边界](docs/ARCHITECTURE.md)：阶段范围、层次、头文件依赖和命名；
- [Decode 设计](docs/DECODE.md)：有状态 Decoder、指令实例和 Decode API；
- [Lift / IR 设计](docs/IR.md)：Lift 边界、IR builder 和热路径；
- [当前状态与后续范围](docs/ROADMAP.md)：baseline、未决设计和暂不实现的模块。

## 必须保持的规则

- 使用普通 C 数据结构、静态表和函数；不为模拟 OO 而增加对象层。
- 公共符号使用 `pno_` 前缀；公开头文件放在 `inc/pno/`，实现放在 `src/`。
- Decode 和 Lift 语义分离，但保持数据路径紧密。
- `pno_dec_t` 是有状态的流式 cursor；`pno_ins_t` 是可复用的指令实例输出。
- 单条指令热路径禁止依赖 heap allocation、隐式指令列表或不必要的复制。
- `code` 是 Decode -> Lift 的主要 dispatch key；静态语义优先放在描述表。
- `dec.h` 与 `ir.h` 相互独立；`lft.h` 才能桥接两者；禁止循环依赖。
- 未经任务明确要求，不提前设计 TB、JIT、执行器、代码缓存、soft-MMU、Tracing 或 TTD。

## 修改与验证

- 设计草案不是自动冻结的 ABI；先阅读对应专题文档，再按实际代码调整。
- 修改公共 API 时，必须同步迁移调用方和相关文档。
- 新增源码或测试目标时，必须接入 `CMakeLists.txt`。
- 至少运行覆盖改动路径的 CMake 配置、构建或专门 smoke check。
- 稳定的跨任务规则留在本文件；具体结构、接口草案和未决问题放在专题文档。

保持规则少而稳定；不要把实现过程和每个字段的设计讨论重新塞回 `AGENTS.md`。
