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
