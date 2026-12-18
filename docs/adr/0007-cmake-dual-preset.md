# ADR 0007：用 CMake 构建，分 host 和 rk3566 两套 preset

**状态**：已采纳

**决策**：
- 整个项目放在一个仓库里，顶层只有一个 CMakeLists。
- `CMakePresets.json` 里定义两个 preset：
  - `host`：x86_64，在 WSLg 上做仿真调试。
  - `rk3566`：交叉编译，使用工具链里的 toolchainfile.cmake。
- 每个应用通过 `PhoneApp.cmake` 提供 `phone_package` 和 `upload` 两个构建目标，也可以脱离仓库单独构建。

**理由**：
- 工具链里本来就带了 CMake 工具链文件。
- CMake 能直接生成 compile_commands.json，方便 clangd 等工具使用。
