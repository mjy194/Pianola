# pianola 设计文档（DESIGN.md）

> 状态：v1.3 设计稿，2026-09-07（对外角色 emu；C 类型一律 pno_）
> 前置：RESEARCH-NOTES.md（研究结论与实测数据）
> 原则：设计先行，实测校准，M0-M6 每步带验证标准

## 1. 分层与契约

对外角色是 **emu**（映射内存、寄存器、回调、`run`）。
C 类型一律 `pno_`：引擎本体 `pno`，架构态 `pno_cpu`，地址空间 `pno_mem`。和已有 `pno_decode` / CLI `pno` 同一前缀。

`pno` **里有** `cpu` 和 `mem`。`pno_cpu` 是寄存器文件，不是第二个会 `run` 的主角。

```
调用方
    │  pno_mem_map / pno_reg_* / pno_hook / pno_run
    ▼
pno                         // 角色: emu
    ├ cpu    pno_cpu        寄存器 + rip + eflags
    ├ mem    pno_mem        guest 地址 ↔ 宿主页 + prot
    ├ trans  Translator     内部
    ├ cache  CodeCache      内部 → Tb[]
    └ hooks
```

| 接口 | 形态 | 依据 |
|---|---|---|
| `pno_decode` / `lift_insn` / `emit_block` | Translator 内部 | 可单测 |
| `tb.h` | Tb + CodeCache | §2.A |
| `pno.h` | 对外 API | 本节 |

### 1.1 对外：`pno`（emu）

```c
pno  *pno_new(void);
void  pno_free(pno *);

int   pno_mem_map(pno *, uint64_t addr, size_t len, uint32_t prot);
int   pno_mem_unmap(pno *, uint64_t addr, size_t len);
int   pno_mem_write(pno *, uint64_t addr, const void *, size_t);
int   pno_mem_read(pno *, uint64_t addr, void *, size_t);

void     pno_reg_write(pno *, int reg, uint64_t);
uint64_t pno_reg_read(pno *, int reg);

int   pno_hook_add(pno *, pno_hook_kind, pno_hook, void *user);
/* SYSCALL | MEM_FAULT | STOP. 回调里可读写 reg/mem, 可 pno_stop */

int   pno_run(pno *, uint64_t pc);   /* 直到 stop / 未处理出口 */
void  pno_stop(pno *);
```

Loader 不是引擎对象：调用方 `pno_mem_map` + `pno_mem_write` + 设 `rip`/`rsp` + `pno_run`。
Syscall 不是引擎对象：`SYSCALL` 回调里读 `rax/rdi/...` 自己办，或默认让 `pno_run` 带着原因返回。

```
pno_run(pc):
  loop:
    if (stop) return
    tb = cache.get(pc)
    if !tb:
      tb = trans.make(p, pc)      // 从 pno_mem 取指
      cache.put(tb)
    pc = tb.enter(p)             // stub 写回 pno_cpu
    switch exit_why:
      SYSCALL → hook 或返回给调用方
      FAULT   → hook 或返回
      STOP    → return
```

### 1.2 对内

`pno` 持有的两块可见状态：

| 成员 | 类型 | 不变量 |
|---|---|---|
| `p->cpu` | `pno_cpu` | 块间唯一架构态；`pno_reg_*` 就是读写它 |
| `p->mem` | `pno_mem` | 映射表；取指、load/store、`pno_mem_*` 同一套 |

其余不对外：

| | 一句话 |
|---|---|
| `Translator` | `make(p, pc) → Tb`，从 `p->mem` 取指 |
| `CodeCache` | get / put / drop_page / clear |
| `Tb` | 一块已译区；`enter` 跳自己的 host，stub 写回 `p->cpu` |

`mem_unmap` / 写可执行页 → `cache.drop_page`。
不单独成对象：Decoder、JIT、Dispatcher、Loader、Syscall 实现。
不要再做一个会 `run()` 的 CPU 类型——环在 `pno_run`。

链接以后打在 Tb 出口上，Cache 加反向边，`pno_*` API 不变。
Amber 是旁路，以后 `pno_hook` 或独立录制对象。

### 1.3 `struct pno`

```c
typedef struct pno {
    pno_cpu    cpu;
    pno_mem    mem;
    Translator trans;     /* 不对外 */
    CodeCache  cache;     /* 不对外 */
    pno_hook   hooks[/* SYSCALL, MEM_FAULT, STOP */];
    bool       stop;
} pno;
```

`pno_run` = §2.F 的 A6。`tb_dispatcher` 收进这里，不再是 Cache 的方法。
`tb_translate` 改为 `trans.make(p, pc)`：取指走 `p->mem`，填的 Tb 进 `p->cache`。

### 1.4 `pno_cpu`

取代 `tb.h` 的 `GuestState`。就是 cpu，一个类型，成员 `p->cpu`。

```
gpr[16]     x86-64 r64 顺序; gpr[15] 永不驻留（host r15 = &p->cpu）
rip
eflags
```

ISA 架构态。`pno_reg_read/write` 只动这里。块内驻留到块尾必须写回（A4）。

`exit_why` **不是** CPU 架构的一部分，是 stub 的 ABI：host `r15` 已指向这块内存，出口原因写在同一 struct 尾上。概念上属于 `pno_run`。

`pno_run` 入口：`cpu.rip = pc`。返回时 `cpu.rip` 已是下一条。

### 1.5 `pno_mem`

不变量：guest 地址 ↔ 宿主页 + R/W/X。取指、load/store、`pno_mem_*` 同一张表。

```c
enum { PNO_MEM_R = 1, PNO_MEM_W = 2, PNO_MEM_X = 4 };

typedef struct pno_mreg {
    uint64_t guest;     /* 4K 对齐 */
    size_t   len;
    uint8_t *host;      /* v1: pno mmap 出来的, 调用方不持有 */
    uint32_t prot;
} pno_mreg;

typedef struct pno_mem {
    pno_mreg *reg;
    int n, cap;         /* v1 线性表; ELF hello 个位数段 */
} pno_mem;
```

规则：

- 映射页对齐、互不重叠。`pno_mem_map` 失败则不改表。
- `mem_lookup(addr, n, need)`：跨段或 prot 不够 → FAULT，不返回半截指针。
- 译码取指要 `X`。load 要 `R`，store 要 `W`。
- `pno_mem_unmap` / 对 **X 页** 的 `pno_mem_write` → `cache.drop_page`（A5）。
- guest 自修改：v1 不在每条 store 上探 SMC。X 页不要带 `W`；store 打到 X 页 → FAULT。hello 不需要自修改。

内部只要 `mem_lookup`。`pno_mem_read/write` 是它的对外包装。

### 1.6 三者怎么接

```
trans.make     mem_lookup(pc, …, X) 取指 → 写出 Tb 进 cache
tb.enter       体里的 load/store 同样 mem_lookup（以后 SFI 只改这一层 emit）
stub           写回 pno_cpu, rax=next, exit_why
pno_run        看 exit_why: 普通 → 再 lookup; SYSCALL/FAULT/STOP → hook 或返回
pno_mem_unmap  cache.drop_page
```

---

## 2. TB

TB 不是「QEMU 有什么我们就抄什么」。先钉**所有 DBT 都必须有的能力**，再按本产品裁剪编码。链接一旦做，会多出一组**推论必须**——那不是优化细节，是链接的正确性代价。

### 2.A 必须能力（与哪家实现无关）

翻译不能逐条永远解释（太慢），也不能一次译完全程（控制流未知、代码会变）。所以必须有一个**有界、可缓存、可失效**的翻译区。TB 就是这个区的运行时记录。dispatcher 是它的驱动环。

| # | 能力 | 要回答的问题 | 缺了会怎样 |
|---|---|---|---|
| A1 | 身份与查找 | 当前 guest 上下文有没有已译代码？ | 每次重译，或执行错上下文的代码 |
| A2 | 有界翻译单元 | 何时停止翻译？ | 翻译不终止 / 失效粒度爆炸 |
| A3 | 代码驻留与溢出 | host 字节放哪，满了怎么办？ | 无法执行，或内存无限涨 |
| A4 | 架构态提交 + 慢出口 | 离开译码时 guest 态如何一致？未知后继/syscall/故障走哪？ | ABI 崩、信号看到半成品寄存器 |
| A5 | 失效反向索引 | guest 内存 X 变了，哪些翻译作废？ | SMC / munmap / 写代码页 → 执行陈旧译码 |
| A6 | dispatcher | lookup → (miss 则译) → 执行 → 处理出口 | 没有主环 |

A1 的键 **至少**含 guest PC；几乎总还要 mode/flags（同一字节流在不同模式下是不同 ISA）。v1 可以 flags=0，但键形状必须留这个槽。

A2 必须有停规则。停什么是业务：基本块 / 直线 / trace 都是合法编码，**不能不停**。

A4 的慢出口是正确性必须。直跳链接不是：没有链接，引擎仍能跑对（解释器、unchained JIT 都是合法 DBT）。
链接改变的是**块边界要不要付 dispatcher 税**。要付就能正确；要不付才有 ≤2× native。

A5 在「永不链接」时退化成「从表里摘掉」；一旦有链接，失效必须先拆边，见 2.B。

Linux user-mode 产品还有一条 **A7 宿主 PC → guest PC**（信号、以后的 amber/gdb）。这是产品必须，不是性能优化。v1 结构体可以暂不存 `insn_off`，但不能从能力清单里删掉——M4 信号路径会要。

A1 的命中就是「走慢路径再回到已经译过的逻辑」——这是必须的。第一次 miss 翻译，之后 lookup 命中直接进同一块 TB，不重译。没有命中就没有翻译缓存。
行业词 **链接 / block linking** 不是这件事。链接 = 在出口机器码上补丁，下次连 lookup 都不走。命中仍进 dispatcher；链接绕过 dispatcher。


### 2.B 链接：对本产品是必须，对「作为一类 DBT」不是

正确性上可无；pianola 的性能目标（≤2× native）上必须有。
没有它，块边界停在 ~6–7 TSC 的 A6 慢路径，跟 native 差的就是这段税，2× 打不住。
所以本产品 **M3 必须交付链接**。它仍单列成 B，是因为：做了链接，A5 失效会多出一组正确性推论——这组推论不是「每家 DBT 都有」，是「凡做链接的家都必须有」：

| # | 推论 | 原因 |
|---|---|---|
| B1 | 可补丁的直接后继 | 否则「链接」没有落点 |
| B2 | 反向边 | 目标失效时必须找到所有指向它的入口并拆掉 |
| B3 | 拆链后仍是合法慢出口 | 补丁必须可逆，回到 A4 |
| B4 | 链接与失效互斥的安全点 | 不能在正在执行的边中间拆；v1 单线程 ⇒ dispatcher 里拆即可 |

间接跳（ret / `jmp r`）的加速（jmp cache、shadow ret stack）才是本产品 v1 真可选。不是 B1–B4。v1 间接走 A4 慢出口。

热度计数、阈值 N、trace 升层：全是策略，不是能力。

### 2.C 本产品画像 → 编码

```
产品    Linux user-mode, x86-64 same-ISA, 单线程 v1
性能    无插桩 ≤2× native → 链接是产品必须 (2.B)，不是可选项
隔离    SFI 沙箱 (M5) —— 落在 emit 插槽, 不进 TB 结构
取证    amber 录制 (M6) —— 需要 A7, v1 只留 n_insns
非目标  system-mode / 跨 ISA / 多 vCPU / v1 gdb
```

| 能力 | 本产品编码 | 不选 / 推迟 |
|---|---|---|
| A1 查找 | `(guest_pc, flags)` 链哈希，16K 桶；v1 flags=0 | QHT、并发哈希 |
| A2 停规则 | **基本块**：控制转移即闭；另：512 insn、第 3 guest 页、host>64K | trace / superblock（第二梯） |
| A3 驻留 | bump arena，host 用 u32 偏移；满则 **全量冲刷** 不回收洞 | LRU、按块释放 |
| A4 提交 | `pno_cpu` 是块间唯一真源；unchained stub 写回后 ret | 解释器式逐条提交 |
| A4 同 ISA | 偷 r15=&p->cpu；cold/hot 双入口；体驻留同名寄存器 | TCG 式全在 env 内存 |
| A5 反向索引 | 页哈希链，TB 占 ≤2 页，`page_next[2]` | QEMU user interval tree；system PageDesc |
| A6 环 | 最小 C dispatcher | 汇编 dispatcher（未证明必要） |
| A7 PC 锚 | v1 不做 insn_off；M4 侧表补 | 现在就塞进 128B 头 |
| B1 后继 | 正好 2 个 DIRECT 槽（jcc 两侧 / 单 jmp） | 多出口 trace |
| B1 补丁 | x86-64 `jmp rel32 +0` 紧跟 stub；chain 改 rel32，unchain 写 0 | 存 orig[16]；jmp rel16（长模式不存在） |
| B2 反向边 | 显式 `PredRef` 池 | QEMU LSB 打包指针 |
| B3 可逆 | stub 字节永不覆盖 | 覆盖出口再靠 orig 还原 |
| 策略 | dispatcher 命中 N=8 后链 outgoing；间接永不链 | jmp_cache、shadow ret、exec_count 进生成码 |
| 安全 | M3 允许 RWX 单映射；M5 双映射 W^X，API 仍是 host_off | 结构体为 W^X 分叉 |
| 并发 | 无 | `jmp_lock`、CF_PARALLEL |

SFI 掩码、lazy flags、PnoOp 都在 translator，**不是 TB 能力**。TB 只认 translator 交出来的：host 字节、入口、可链槽、覆盖页。

### 2.D 字段对照（结构体按能力长，不按 QEMU 长）

```
A1  guest_pc, flags, hash_next
A2  guest_size, n_insns          (n_insns 兼 A7/amber 预备)
A3  host_off, host_size
A4  cold_off                     (慢入口 = 从 pno_cpu 装载再进 body)
A5  n_pages, pages[2], page_next[2]
A6  (无字段, 是 pno_run)
A7  — v1 空缺; 以后 insn_off 侧表

B1  n_chain, chain[2] {guest_target, jmp_off, kind, patched}
B2  preds
B3  (编码约束: stub 布局, 无 orig[])
B4  state=INVALID; cc.gen; flush 只在 miss

业务  hot_off          same-ISA 链接入口, 不是 A 类
业务  exec_count       策略 N=8, 不是 A 类
```

`sizeof(TB)=120`。128B 是内存目标，不是能力。

### 2.E A4 的 same-ISA 编码（业务，但是正确性）

QEMU 把 CPUState 放 `env`，A4 可以含糊。我们是 same-ISA：块内 guest 寄存器就是 host 寄存器，A4 必须写成 ABI，否则 `-O2` 把 dispatcher 的 rbx 砸掉（2026-09-06 `minitb2` SIGSEGV）。

```
r15 = &p->cpu         含 chain 全程保留
guest r15             只活在 cpu.gpr[15]
dispatcher            只 call cold
chain 目标            只许 hot     —— 链到 cold 会二次 push
unchained             写回 cpu + pop r15 + rax=next_pc + ret
chained               jmp rel32 target.hot, 不写回、不 pop
STOP/SYSCALL/间接     只走 unchained, 不 patch     —— 仍是 A4, 不是 B1
C 跨 cold()           只信任 rax 与 pno_cpu, 不信任 rbx/r12
```

「帧协议免费」作废。帧是 A4 在 unchained 路径的编码。链接省的是写回+ret+哈希+再装载，不是省掉 A4。

v1 体寄存器建议先 caller-saved 子集（rax/rcx/rdx/rsi/rdi/r8–r11）+ r15=GS，其余走 GS。全 15 个驻留要把 callee-saved 在 cold/unchained 进出栈，M3 会被 ABI 细节淹没。这是业务范围，可再拍。

DIRECT 槽的 x86 模板（B1+B3 的编码）：

```
    E9 00 00 00 00      jmp rel32 +0     ; 落入紧随 stub
stub:
    writeback; pop r15; mov rax, guest_target; ret
```

jcc 本身不 patch；fall/taken 各一条模板。

### 2.F 主环（A6 = `pno_run`）

```
lookup  (pc, flags)                 # A1
miss    → 若 arena 满: flush         # A3
        → trans.make(emu, pc); insert hash+page_hash
hit     → call cold                  # A4
        → next=rax
        → rip=next                   # 基础环到此为止, 无链
        → 非普通 exit_why → hook 或返回
invalidate(tb):
        摘 hash + page 链            # A1 A5
        state=INVALID
        # 无链接时无边可拆; M3b 再在摘表前 unchain
flush:  清表, used=0, gen++          # A3; 只允许 miss 安全点
```

实现顺序：**先 A 环，链接后加。** 出口仍按 2.E 发 `jmp rel32 +0` 再跟 stub（多 5 字节），M3b 只写 rel32 / 挂 PredRef，不必重译。若现在把出口收成「直接 stub、没有 E9」，后加链接就要改 emit。

---

## 3. 两条路径

翻译路径（冷）：decode→lift→IR→块尾物化 flags→emit→登记 A 字段→入表。
三 slab 池（TB / 代码 arena；PredRef 池随 M3b 再启用），翻译路径零 malloc。

执行路径（热）：先只有 A6 慢环（lookup 命中即「回到已译逻辑」）。直跳补丁是 M3b。

## 4. 性能目标

- 无插桩基线 ≤2× native（DynamoRDR 锚点）——这是**做 2.B 的理由**
- 链接后块切换 ≤4 TSC（minitb3 曾测 3.4；须在 2.E ABI 下重测才算数）
- 未验证：I-cache（3 块乒乓是下界；万级 TB 的块间 miss 需 M3 后补测）
- 预留：arena 按执行序摆放 TB（链接图重边相邻）——业务，非能力

## 5. 内存目标

| 项 | 目标 | 手段 |
|---|---|---|
| TB 元数据 | ≤128B | 字段只为 A/B 服务；host u32；无 orig[] |
| 代码膨胀 | 1:1 + 桩/出口 | 桩固定，缝合摊薄 |
| 总量 | 10⁴ TB ≈ 1.5MB + 40MB 代码 | arena 默认 256MB，全量冲刷 |

## 6. 里程碑

```
M0  iced-ffi + PnoOp 映射     → DecoderTest64 子集回归
M1  lift + IR                 → 对拍 qemu -d op
M2  emit + 单块               → 出口 = jmp+0 模板 + stub（给 M3b 留补丁点）
M3  TB 基础生命周期           → 只 A1–A6: 多块 lookup / 失效 / 冲刷, 不链
M4  pno API 上的 hello 套件    → 引擎外 map+write+syscall hook；引擎仍无 Loader
M3b 链接                      → 写 rel32 + PredRef; 不挡 M4
M5  SFI + W^X                 → minisfi 收编; codecache 双映射
M6  amber 录制最小版          → A7 必须可用
```

M3 验收（无链接, -O0 与 -O2 都过）：

1. 3 块乒乓 unchained：guest rax 正确；第 2 次起 lookup 命中不重译
2. 同页两 TB，`invalidate_page` 两个都消失
3. flush：lookup 全 miss、`gen++`、再译再跑正确
4. 强制 C 侧保活 `rbx`：跨 `cold()` 不炸（A4 ABI）

M3b 再补：chain 后 dispatcher 命中下降；unchain 回 stub；invalidate 拆 preds。

## 7. 待拍板（只剩业务，能力层已冻）

1. PnoOp 映射：build 生成（建议）vs 手写
2. arena 初始 256MB vs 64MB（默认 256MB，可配）
3. v1 体寄存器：caller-saved 子集（建议）vs 15 gpr 驻留
4. N=8 可改，改了只影响策略，不改结构

## 附：已实测的 TB 常数（i9-185H, TSC 口径）

| 配置 | TSC/切换 | 对应 |
|---|---|---|
| 未链接 + 帧协议 6.4（09-06 -O2）/ ~6.8（09-05） | A6+A4 慢路径下界 |
| 未链接 + 驻留 rbx/r12：-O2 SIGSEGV | A4 编码失败 |
| 链接 ~3.4（09-05, 旧 ABI） | B 的收益；须在 2.E 下重测 |
| 块内 ~1.3/insn（minijit） | 与 TB 无关的发射质量 |

3 热块乒乓、全 L1、预测完美——下界不是期望值。
