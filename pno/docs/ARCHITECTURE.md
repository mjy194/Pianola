# Pianola 架构边界

## 当前阶段

Pianola 是 C 实现的 x86-64 二进制翻译 / 执行引擎。当前只实现并验证：

```text
guest bytes -> Decode -> Lift -> IR stream
```

当前阶段不提前实现 TB、JIT、执行器、代码缓存、soft-MMU、Tracing 或 TTD；任务明确要求时除外。

## 数据流

```text
guest bytes
    |
    v
 pno_dec_t          有状态的字节 / IP 游标
    |
pno_dec_decode()
    v
 pno_ins_t          一条指令的实例数据
    |
    | pno_lft_one()
    v
 pno_irb_t          IR stream builder
    |
    v
 IR stream
```

Decode 和 Lift 在语义上分离，但数据路径保持紧密：解码结果写入一个可复用的 `pno_ins_t`，随后直接交给 Lift。

## 领域边界

### Decode domain

Decode 负责 decoder state、指令实例、instruction code、decode mode 以及解码所需的内部状态。Decode 不依赖 IR。

### IR domain

IR 负责 IR instruction 和 builder state。IR 不依赖 Decoder 的内部结构。

### Lift bridge

Lift 读取 `pno_ins_t`，依据 `code` 和静态描述生成 IR；它是 Decode domain 与 IR domain 之间的桥接层。

## 公共头文件

当前公开头文件布局：

```text
inc/pno/
├── dec.h
├── ir.h
└── lft.h
```

依赖必须单向：

```text
dec.h ----\
           >---- lft.h
ir.h  ----/
```

因此：

- `dec.h` 不依赖 `ir.h`；
- `ir.h` 不依赖 `dec.h`；
- `lft.h` 可以依赖 `dec.h` 和 `ir.h`；
- 不形成循环依赖。

## C 设计取向

- 优先使用 struct、enum、静态表和普通函数；不人为构造 OO 对象体系。
- 公共协议保持小而明确；内部表示不因草案示例提前冻结。
- Decode / Lift 热路径不为单条指令分配 heap 对象。
- 静态语义优先由 `code` 查询描述表，不重复塞进每个指令实例。
- 只有在实际实现出现稳定、明显的重复模式后，才增加 helper 或抽象。

## 命名与目录

- 公共符号统一使用 `pno_` 前缀。
- 文件名保持短小：`dec.h`、`dec.c`、`ir.h`、`ir.c`、`lft.h`、`lft.c`。
- 文件内部的 `static` 函数可以使用简短名称，不强制 `pno_` 前缀。
- 公开头文件放在 `inc/pno/`；实现放在 `src/`。

具体 Decode、IR 以及未决设计分别见：

- [DECODE.md](DECODE.md)
- [IR.md](IR.md)
- [ROADMAP.md](ROADMAP.md)
