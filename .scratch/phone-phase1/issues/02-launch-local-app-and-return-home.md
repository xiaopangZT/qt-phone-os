# 02: 从桌面启动本地应用并回到桌面

**What to build:** 把 hello 示例应用编译后，按约定的目录布局手动放到 apps 目录下，它就会出现在桌面上。点击图标后，hello 作为独立进程启动，以 Wayland 客户端的身份在合成器里全屏显示。从底部手势条上滑可以回到桌面。

本工单同时交付第一版 SDK，内容包括：
- 应用构建函数（`phone_add_app`）：按约定布局产出 manifest、bin/ 和 icon
- 共享的 AppWindow QML 组件
- 统一配置软键盘（AppWindow 内置 InputPanel，见 ADR 0008）

**Blocked by:** 01

**Status:** done

- [x] 注册表扫描所有 `apps/*/manifest.json`，以列表模型的形式暴露给桌面。以下情况直接忽略并记录日志：
  - manifest 非法
  - id 和所在目录名不一致
  - arch 和当前设备不符
- [x] 启动应用时设置 DESIGN.md §4.4 列出的全部环境变量，工作目录设为应用目录
- [x] 合成器能把新出现的 xdg toplevel 窗口和对应的应用进程关联起来，并全屏显示
- [x] 底部手势条上滑可以回到桌面
- [x] hello 能用两个 preset 分别构建，在 WSLg 和板子上都能正常启动
- [x] 核心库层测试覆盖：
  - 注册表扫描，包括合法和各种非法 manifest
  - 启动参数和环境变量是否正确
  
  进程启动通过一个可替换的启动器接口完成，窗口事件也通过一个可注入的窗口事件源传入，测试里可以替换掉这两者

## Comments

- 2026-12-20: 完成。
  - 核心库：
    - `AppManifest`：解析并校验 manifest。
    - `AppRegistry`：应用列表模型；用 QFileSystemWatcher 监视目录，有变化时自动重新扫描。
    - `ProcessLauncher`：启动器接口，正式实现是 `QProcessLauncher`。
    - `AppLifecycle`：管理前台应用；窗口通过 `windowCreated(pid, window)` 注入。
  - 测试：`tst_appregistry` 和 `tst_applifecycle`，用 FakeLauncher 加普通 QObject 模拟窗口。
  - SDK 改为静态库：包含 `Phone::Application`、`import Phone.Sdk 1.0`（AppWindow）和 `phone_add_app`。应用构建后输出到 `<build>/sim/apps/<id>`。
  - Launcher：
    - XdgShell 收到新窗口后发 sendFullscreen，并按客户端 pid 关联到对应应用。
    - 桌面是图标网格，底部有手势条，上滑超过 120 像素回到桌面。
    - 调试参数 `--launch <appId>`。
  - 验证情况：
    - WSLg：启动 hello 和显示桌面都已截图确认。
    - 板子：截图确认应用显示正常；用户手动确认了三步：点图标打开应用、上滑回桌面、再次点击回到原窗口，计数仍在。
  - 偏离原计划的地方：
    - 软键盘：一度误判为 Qt 5.15 不支持在客户端使用（实际上只是警告），已更正，见 ADR 0008。
    - SDK 从共享库改为静态库（DESIGN §4.5 已同步）。
    - 环境变量里新增 `PHONE_APPENV_<NAME>` 前缀，用于调试时向应用透传或覆盖变量。
  - 注意：宿主机缺少 `QtQuick.Layouts` 模块，所以 hello 不使用 Layouts。
- 2026-12-20（后续）：
  - 修复：从手势条上滑回桌面、再回到应用后，手柄的位置错位。原因是 DragHandler 松手后不会清零 translation，现在手柄偏移只在拖动过程中生效。
  - 软键盘按 custom_weather 的做法放回应用内，键盘停在手势条上方。用户在板子上确认键盘能输入、手柄位置正常。
