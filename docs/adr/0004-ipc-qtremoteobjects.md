# ADR 0004：应用和系统之间的 IPC 用 QtRemoteObjects

**状态**：已采纳

**分工**：
- 窗口相关的操作（关闭、激活等）走 Wayland 协议。
- 应用向系统发起的请求走 QtRemoteObjects，Launcher 作为服务端，监听 `local:phone.system`。

**实现方式**：
- 接口用 `.rep` 文件定义，由 libphone-sdk 封装后提供给应用。
- 第一阶段只做最小接口：`requestHome`、`launchApp`、`showToast`，再加系统信息查询。

**理由**：
- 参考项目已经验证过这条路可行。
- 接口类型安全，而且不需要在 Buildroot 上额外启动一个 D-Bus session bus。

**实现记录（工单 08）**：
- `.rep` 放在 `sdk/ipc/phonesystem.rep`，SDK（replica）和 Launcher（source）共用这一份。每个 slot 返回 QString：空字符串表示成功，否则是失败原因。
- 宿主机的系统 Qt 没有 RemoteObjects，所以 IPC 是可选编译的，测试在板子上跑。
- **已知限制**：调用方身份（callerId）是应用自报的 `PHONE_APP_ID`，socket 也没有限制权限。任何能连上 socket 的进程都可以冒充前台应用。“只有前台应用能回桌面或打开应用”这条规则，目前只能防止应用误用，挡不住恶意应用。后续可以用 SO_PEERCRED 拿到对端 pid，再用 AppLifecycle 映射到 appId。QtRO 不直接暴露连接，需要自己实现 server 端的 IO。
