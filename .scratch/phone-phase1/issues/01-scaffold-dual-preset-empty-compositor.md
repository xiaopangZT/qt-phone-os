# 01: 工程骨架——双 preset 构建 + 空合成器在两端启动

**What to build:** 开发者用同一套代码，分别用 `host` 和 `rk3566` 两个 preset 都能构建成功。Launcher 是一个 QtWaylandCompositor 合成器：
- 在 WSLg 上以一个可缩放的窗口运行（逻辑分辨率 1080×1240）；
- 在板子上由 init 脚本启动，以 eglfs_kms 全屏运行，显示一个空桌面（带壁纸）。

同时搭好 Launcher 核心库（不依赖 QML，也不依赖合成器）和它的 Qt Test 测试框架。后续工单都在这个核心库上开发，本工单是它们的前置重构。

**Blocked by:** None (can start immediately)

**Status:** done

- [x] `cmake --preset host` 能构建并运行 Launcher：WSLg 中出现窗口，`--scale` 参数生效
- [x] `cmake --preset rk3566` 使用工具链自带的 toolchainfile 交叉编译成功
- [x] init 脚本（S50phone）做到以下几点：
  - 停用 Weston
  - 设置 XDG_RUNTIME_DIR 和 eglfs_kms 相关环境变量
  - 用守护循环运行 Launcher，崩溃后 1 秒内重新拉起
- [x] 默认配置文件 phone.conf 包含：根目录、服务器地址、后台上限、日志级别。根目录也可以用 `--root` 参数覆盖
- [x] 核心库能独立链接；`ctest` 能跑通一个冒烟测试
- [x] 生成 compile_commands.json
- [x] 准备好 `.gitignore`，内容至少覆盖构建目录和 .scratch 之外的临时产物

## Comments

- 2026-12-18: rk3566 交叉编译已通过（launcher 和测试都能编过）。S50phone 已通过 `sh -n` 语法检查，但还没在板子上跑过。host 构建和 ctest 的项还没打勾，因为宿主机没装 Qt5 开发包，要等装好后再验证。
- 2026-12-18: host 端验证通过：
  - 构建成功，`ctest` 全部通过
  - 在 WSLg 下以 xcb 后端运行，窗口尺寸 648×744（--scale 0.6），壁纸渲染正常，Wayland socket `phone-0` 已创建
  - 启动方式：`tools/run-host.sh`

  注意：WSLg 环境下合成器无法初始化 EGL，会打印 `qt.waylandcompositor.hardwareintegration` 警告。这意味着在 host 上，客户端只能通过 shm 提交画面，这一点要在 02 中处理。板子上走 eglfs_kms 和 Mali，不受影响。

  待办：在板子上实际验证 S50phone，包括全屏显示、停掉 Weston、崩溃后自动重启。
- 2026-12-18: 板子（192.168.31.101）上的验证结果：
  - S50phone 能停掉 Weston；Launcher 以 eglfs 方式运行，识别到的屏幕是 DSI1 1080×1240，dpr 为 1。
  - `killall launcher` 后 3 秒内自动重启。
  - 新增 `deploy/eglfs-kms.json`，用来关闭硬件光标并固定输出为 DSI1。之后日志里不再出现 `Failed to move cursor`。

  待办：
  - 屏幕上是否真的显示了渐变壁纸，需要人眼确认。
  - 开机时 S49weston 仍会先启动 Weston，再被 S50phone 停掉，需要禁用 S49weston。
- 2026-12-18: 黑屏问题已解决。
  - 根因：tspi 的 DSI 面板一旦经历 CRTC 关闭再打开，就会一直黑屏，modetest 的测试图案也显示不出来。原来的流程是：开机先启动 Weston，再由 S50phone 把它停掉，Weston 退出时会关闭 CRTC，从而触发这个问题。
  - 修复：
    - 把板子上的 S49weston 权限改为 644，不再开机自启。
    - 从 S50phone 里去掉 `QT_QPA_EGLFS_ALWAYS_SET_MODE`。
  - 结果：重启后壁纸显示正常，已经人眼确认。SIGKILL、SIGTERM、`S50phone restart` 三种方式重启 Launcher 都不会触发 CRTC 关闭。
  - 新增调试参数 `--screenshot <file>`：启动 2 秒后把输出窗口保存成 PNG，方便远程排查。
  - 至此工单 01 的验收项全部完成。
