# pianola 纯二进制执行引擎系统架构图

```mermaid
graph TD
    classDef inputStyle fill:#f8fafc,stroke:#64748b,stroke-width:1.5px,color:#0f172a,rx:4px;
    classDef pipeStyle fill:#eff6ff,stroke:#3b82f6,stroke-width:1.5px,color:#1e3a8a,rx:4px;
    classDef execStyle fill:#fefce8,stroke:#eab308,stroke-width:1.5px,color:#713f12,rx:4px;
    classDef stateStyle fill:#f1f5f9,stroke:#475569,stroke-width:1.5px,color:#0f172a,rx:4px;
    classDef extStyle fill:#ffffff,stroke:#94a3b8,stroke-width:1.5px,stroke-dasharray: 4 4,color:#475569,rx:4px;

    %% 1. 外界输入
    subgraph S_INPUT ["0. 原始指令流输入 (Raw Instruction Stream / Loader-less)"]
        GUEST["原始机器码流 Raw Bytes\n(内存中的操作码序列)"]:::inputStyle
    end

    %% 2. 翻译管线 (冷路径)
    subgraph S_TRANS ["1. 翻译流水线 Translator (冷路径: Cache Miss 触发)"]
        DEC["变长解码器 Decoder\n(pno_dec_t ➔ 40B 紧凑实例)"]:::pipeStyle
        LFT["语义提升器 Lifter\n(平铺 POD 瘦 IR + Lazy Flags)"]:::pipeStyle
        JIT["机器码发射器 Backend\n(窥孔宏融合 + SFI 掩码插桩)"]:::pipeStyle

        DEC -->|"指令实例 (pno_ins_t)"| LFT
        LFT -->|"瘦 IR 流 (pno_ir_t)"| JIT
    end

    %% 3. 执行与代码缓存 (热路径)
    subgraph S_EXEC ["2. 执行与代码缓存 Runtime (热路径)"]
        DISPATCH["调度主环 Dispatcher\n(pno_run 驱动环)"]:::execStyle
        CACHE[("代码缓存 CodeCache\n(Bump Arena 存储)")]:::execStyle
        TB["已编译块 Translation Block\n(Cold 装载入口 / Hot 直连入口)"]:::execStyle

        DISPATCH <-->|"1. 查找 / 命中"| CACHE
        CACHE -->|"2. 调用入口"| TB
        TB -.->|"块直连 (Block Linking)\n绕过 Dispatcher 减少跳转税"| TB
        TB -->|"3. 慢出口 Stub (写回状态)"| DISPATCH
    end

    %% 4. 架构状态底座
    subgraph S_STATE ["3. 引擎架构状态 (struct pno)"]
        CPU["架构寄存器 pno_cpu\n(GPR[16] + rip + eflags | 固定 r15 锚点)"]:::stateStyle
        MEM["地址空间 pno_mem\n(Guest ↔ Host 裸页映射 | 64MB SFI 沙箱)"]:::stateStyle
    end

    %% 外界交互
    HOST["外部调用方 / 宿主环境\n(负责灌入内存与接管 syscall)"]:::extStyle

    %% 跨子图主数据流
    GUEST -->|"取指裸字节"| DEC
    JIT -->|"发射机器码 (写入新 TB)"| CACHE
    TB <-->|"访存与寄存器读写"| S_STATE
    DISPATCH -->|"遇到 syscall 暂停交还"| HOST

    linkStyle default stroke:#475569,stroke-width:1.5px;
```

### 架构图核心要点说明：
1. **输入纯粹**：输入为原始指令流（Raw Instruction Stream），无操作系统文件格式加载器（Loader-less），无系统调用内核模拟。
2. **冷热路径分工明确**：
   * 冷路径（翻译管线）：`Decoder (40B)` $\to$ `Lifter (Lazy Flags)` $\to$ `Backend (宏融合+SFI)`；
   * 热路径（执行与直连）：`Dispatcher` 驱动，未直连走 Stub，直连后实现块间直接跳转，减少调度器查表开销。
3. **架构状态基底清晰**：
   * `pno_cpu`：严格遵循 ABI，固定 `r15=&p->cpu` 规避编译器优化踩踏；
   * `pno_mem`：提供段映射与 64MB SFI 掩码沙箱。
