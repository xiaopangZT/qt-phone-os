# 05: 更新 + 卸载

**What to build:**
- 服务器上的 versionCode 比本地新时，商店里该应用显示"更新"按钮。更新完成后，应用的数据目录保持原样。
- 在桌面上长按图标，或在商店里操作，都可以卸载应用，程序目录和数据目录会一起删除。
- 如果要更新或卸载的应用正在运行，先把它停掉。

**Blocked by:** 04

**Status:** done

- [x] 判断是否有更新只比较 versionCode
- [x] 更新复用安装流程（staging → rename），只替换 `apps/<id>`，不动 `data/<id>`
- [x] 卸载删除 `apps/<id>` 和 `data/<id>`，然后刷新注册表
- [x] 应用正在运行时，按以下顺序停掉它，然后再执行更新或卸载：
  1. 发送 xdg close
  2. 超时后发送 SIGTERM
  3. 再超时发送 SIGKILL
- [x] 桌面长按图标进入编辑态，显示卸载入口，卸载前有确认提示
- [x] 核心库层测试覆盖：
  - 更新后数据仍在
  - 卸载后数据被清除
  - 正在运行的应用会先被停止

## Comments

**2026-12-20 实现总结**

决定（已和用户确认）：只在 PackageManager 对外接口这一层写测试；商店里长按已安装的一行来卸载；停止时每一级等 3 秒，写进 phone.conf（`[lifecycle] closeTimeoutMs`、`termTimeoutMs`）。

- `AppLifecycle::stop(appId)`：有窗口时先发 `closeRequested(window)`，由 main.qml 调 `toplevel.sendClose()`；`closeTimeoutMs` 后发 SIGTERM，再过 `termTimeoutMs` 发 SIGKILL。SIGKILL 后再等一个 `termTimeoutMs` 还不退出就放弃等待（打 critical 日志），免得操作永远挂住。进程退出后发 `appStopped`。没有窗口时直接发 SIGTERM。停止过程中和 `setLaunchBlocked` 期间，`launch()` 都拒绝启动。`ProcessLauncher` 新增 `terminate` 和 `kill`。
- `PackageManager`（新增）：`install` 用于安装和更新，`uninstall` 用于卸载，都是先等应用停下来再操作，期间状态为忙并锁住启动。更新复用 PackageInstaller，只替换 `apps/<id>`。卸载时先把 `apps/<id>` 挪进 staging，刷新注册表，再删除它和 `data/<id>`。内置应用、未安装的应用、正在操作的应用都会被拒绝。
- StoreClient 改为通过 PackageManager 操作，状态 `Installing` 改名为 `Busy`（安装、更新、卸载进行中）。
- UI：
  - 桌面：长按图标进入编辑态，图标抖动，非内置应用左上角显示"−"；点空白处或右上角"完成"退出编辑态。
  - 商店：长按已安装的一行可以卸载。
  - 两处共用 `ConfirmDialog`："卸载“X”？应用和它的所有数据都会被删除。"
- 测试：`tst_packagemanager` 共 9 个用例，覆盖更新后数据还在、卸载后数据被删、更新前先停掉运行中的应用（期间不动目录、不能启动）、不响应的应用按 close → SIGTERM → SIGKILL 逐级升级、没有窗口时直接 SIGTERM、同一应用的操作互斥、拒绝未安装和内置应用。做了变异检查：跳过先停应用、不删数据目录，都有测试失败。FakeLauncher 和包构造工具抽到了 `fakelauncher.h` 和 `packagetestutil.h`。
- 真机验证：
  - 桌面卸载：成功，数据目录里的 marker 被删除。
  - 从商店重装：成功。
  - 更新正在运行的 Hello（1.0.1 → 1.0.2）：日志里先是 `asking ... to close`，Hello 退出后才安装；marker 保留；staging 和下载缓存为空。
- **顺带修复的问题**：Hello 收到 xdg close 后每次都以 SIGSEGV 退出。为此 SDK 新增了崩溃处理函数（`sdk/src/crashhandler.cpp`），致命信号时把调用栈写到 stderr。拿到的调用栈显示，崩溃发生在 threaded 渲染线程对已销毁的 wl_surface 调用 Mali 的 eglMakeCurrent。SDK 现在默认 `QSG_RENDER_LOOP=basic`（ADR 0009），板子上重复测试 4/4 次正常退出。
- 遗留：应用的 stdout/stderr 目前混在 launcher.log 里，按应用分开写日志是工单 07 的事。
