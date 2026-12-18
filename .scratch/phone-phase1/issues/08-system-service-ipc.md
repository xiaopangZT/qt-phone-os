# 08: 系统服务 IPC

**What to build:** 应用通过 SDK 调用系统能力：
- 回到桌面
- 打开另一个应用
- 显示 Toast
- 查询系统信息（系统版本、服务器地址）

hello 示例为每个能力各放一个按钮，用来演示。

**Blocked by:** 02, 07

**Status:** ready-for-agent

- [ ] 用 `.rep` 文件定义接口。Launcher 作为 QtRemoteObjects 服务端，监听 `local:phone.system`
- [ ] libphone-sdk 封装客户端，同时提供 C++ 和 QML 两套接口。调用方带上自己的 PHONE_APP_ID
- [ ] 系统服务不可用时，SDK 调用以失败结束并返回错误，不能卡住应用
- [ ] 核心库层测试：起一个真实的 QtRO 服务端和一个客户端，验证每个接口都能正确触发对应的核心层行为
