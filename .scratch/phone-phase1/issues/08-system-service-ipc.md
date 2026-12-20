# 08: 系统服务 IPC

**What to build:** 应用通过 SDK 调用系统能力：
- 回到桌面
- 打开另一个应用
- 显示 Toast
- 查询系统信息（系统版本、服务器地址）

hello 示例为每个能力各放一个按钮，用来演示。

**Blocked by:** 02, 07

**Status:** done

- [x] 用 `.rep` 文件定义接口。Launcher 作为 QtRemoteObjects 服务端，监听 `local:phone.system`
- [x] libphone-sdk 封装客户端，同时提供 C++ 和 QML 两套接口。调用方带上自己的 PHONE_APP_ID
- [x] 系统服务不可用时，SDK 调用以失败结束并返回错误，不能卡住应用
- [x] 核心库层测试：起一个真实的 QtRO 服务端和一个客户端，验证每个接口都能正确触发对应的核心层行为

## Comments

**2026-12-20 实现总结**

决定（已和用户确认）：
- 宿主机不编 IPC，测试在板子上跑。
- 只有前台应用能回桌面、打开应用；showToast 和系统信息不限制。
- SDK 返回异步的 Reply 对象。
- 测试切入点：SDK 的 C++ 接口对接 SystemService。

- 接口：`sdk/ipc/phonesystem.rep`。
  - 属性：`systemVersion`、`serverUrl`，只读。
  - slot：`requestHome(callerId)`、`launchApp(callerId, appId)`、`showToast(callerId, text)`，返回 QString，空字符串表示成功。
  - SDK 用 repc 生成 replica，Launcher 核心库生成 source，两边共用这一份 rep。
- `SystemService`（核心库）：
  - 前台检查：callerId 必须等于 `foregroundAppId`。
  - `requestHome`：调用 `goHome()`，并发出 `homeRequested`。
  - `launchApp`：内置应用发 `builtinOpenRequested`，由界面打开；其余应用走 `AppLifecycle::launch`。
  - `showToast`：发出 `toastRequested`。
  - main.cpp 在 `local:phone.system` 上提供服务。旧 socket 残留时 QtRO 会自己清理，重启后照样能监听。
- SDK：
  - `Phone::System`：调用方身份取自 `PHONE_APP_ID`。还没连上服务时监听 `stateChanged`，连上后再发调用；整个调用受超时约束，默认 3 秒，超时就以失败结束。
  - `Phone::Reply`：发出 `finished(ok, error)` 后自行释放，属性名是 `done`，避免盖住同名信号。
  - `Phone::Application` 自带一个 System：C++ 里用 `system()`，QML 里用上下文属性 `phoneSystem`。
  - 没有 QtRO 的构建会编成桩，调用一律异步失败。
- Launcher QML：
  - Toast 改为只显示纯文本，最多 3 行。
  - 收到 `homeRequested` 时调用 `screen.goHome()`。
  - 有应用切到前台时收起商店和多任务界面。
- hello：新增“回到桌面”“打开商店”“显示 Toast”“系统信息”四个按钮，结果显示在按钮下方。版本升到 1.1.0（versionCode 4）。
- 测试：`tst_systemservice` 共 10 个用例，交叉编译后在板子上运行：
  - 系统信息
  - 前台应用回桌面，后台应用回桌面被拒
  - 打开应用、打开未知应用、后台应用打开应用被拒、打开内置商店
  - 任何应用都能弹 Toast
  - 服务不可用时在超时内以失败结束
- 提交前自查后修了 4 处：
  - QML 里同名属性盖住了 `finished` 信号。
  - 应用经 IPC 回桌面或打开应用时，多任务界面和商店页面会残留。
  - 断线重连后，等待中的调用发不出去。
  - Toast 可以显示富文本或超长文字。
- 真机验证：用户实测 hello 的四个按钮全部正常。Launcher 日志里有 `shows toast`、`requested home`、`launches "system.store"` 三条记录。
- 已知限制：callerId 是应用自报的，前台检查只能防止误用，挡不住恶意应用。已写进 ADR 0004；后续可以用 SO_PEERCRED 拿对端 pid 来识别调用方。
