# Pianola

Pianola 是用 C 编写的 x86-64 二进制翻译引擎，目前主要开发指令解码、Lift 和 IR。

## 构建与测试

在仓库根目录使用 CMake 3.20 或更高版本和 C11 编译器执行以下命令。

```sh
cmake -S pno -B pno/build -DPNO_BUILD_TESTS=ON -DPNO_BUILD_BENCH=ON
cmake --build pno/build --parallel
ctest --test-dir pno/build --output-on-failure
```

## 目录

- `pno/` 包含核心库、公共头文件和测试。参见[架构](pno/docs/ARCHITECTURE.md)和[测试说明](pno/docs/TESTING.md)。
- `research/` 包含验证工具、实验代码和[解码器基准记录](research/decoder/bench/README.md)。
- `docs/` 保存项目文章和草稿。
- `artifacts/` 和 `.work/` 供本地实验使用，Git 忽略这两个目录。

常规构建无需下载 iced 源码。运行 SIMD 规格提取脚本时，将 [iced](https://github.com/icedland/iced) 检出到 `research/decoder/iced/`，迁移时本地版本为 `8cfc5f57c08fd2e80a4cec9d3d9d36f642b2de31`。Rust 验证工具的依赖由 `research/decoder/iced-check/` 下的 Cargo 配置管理。
