# ADR 0010：设置应用直接访问系统能力，不走 IPC

**状态**：已采纳（2026-12-23）

**背景**：ADR 0001、0004 规定应用要用系统能力时走 IPC，由 Launcher 提供。设置应用需要控制 WiFi、音量和亮度，这些都不在现有的 `PhoneSystem` 接口里。

**决策**：`apps/settings` 是例外，在自己的进程里直接访问：
- WiFi：通过 libwpa_client 连 wpa_supplicant 的控制 socket。
- 音量：通过 libpulse 连 PulseAudio；声卡通路用 libasound 切换。
- 亮度：读写 `/sys/class/backlight`。

其他应用仍然遵守 ADR 0001 和 0004。

**理由**：
- WiFi 状态机比较复杂，放在独立进程里，出错不会拖垮桌面。
- 不需要为只有一个使用者的功能扩展 IPC 接口。
- 应用以 root 运行，权限足够。

**代价**：
- 应用依赖板子上的 `libwpa_client.so`、`libpulse.so.0`、`libasound.so.2`，不再是“除系统 Qt 外不依赖其他共享库”。
- 以后如果应用改为非 root 运行，设置应用需要单独授权，或者把这些能力移进 Launcher。
- 亮度有两份实现（这里和 Launcher 的 `BoardStatus`），“不低于 5%”和“不碰 `bl_power`”这两条规则要同时遵守。
- 设置应用开机时不运行，所以亮度等由 `deploy/S20phone-restore` 恢复。
