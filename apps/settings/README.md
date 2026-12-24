# 设置

WLAN、声音、亮度和作者信息。应用 id 为 `com.xpang.settings`。直接访问系统能力，不走 IPC，见 [ADR 0010](../../docs/adr/0010-settings-app-direct-hardware.md)。

## 目录

| 路径 | 作用 |
|---|---|
| `main.cpp` | 入口：创建后端并注册给 QML；宿主机上换成假的 wpa_supplicant 和背光 |
| `main.qml`、`qml/` | 界面。`HomePage`、`WifiPage`、`WifiInfoPage`、`AuthorPage` 是页面，其余是组件；颜色和尺寸在 `Theme.qml` |
| `src/wpaclient` | libwpa_client 的异步封装：命令在工作线程执行，事件用信号发出 |
| `src/wifimanager` | WiFi 状态和操作：扫描、连接、失败恢复、保存、忘记 |
| `src/wifiparser` | 控制接口文本的解析（纯函数） |
| `src/netinfo` | IP、掩码、网关、DNS |
| `src/audiocontrol` | PulseAudio 音量；必要时把 `Playback Path` 从 `OFF` 切到 `SPK` |
| `src/brightnesscontrol` | 背光，不低于 5%，不碰 `bl_power` |
| `src/bootrestore` | 把亮度、音量、喇叭通路写到 `boot-restore.conf`，由 `deploy/S20phone-restore` 在开机时恢复 |
| `src/fakesupplicant` | 假的 wpa_supplicant，用于宿主机仿真和测试 |
| `assets/local/avatar.png` | 真实头像，不进 git；没有时用占位图（见 `docs/ASSETS.md`） |

## 测试

宿主机依赖：`libwpa-client-dev libpulse-dev libasound2-dev`。

```bash
ctest --preset host -R tst_settings
```

真机检查工具（在板子上直接驱动同一套后端代码，不经过界面）：

```bash
cmake --preset rk3566 -B build-rk3566-tests -DPHONE_BUILD_TESTS=ON
cmake --build build-rk3566-tests --target settings_boardcheck
scp -O build-rk3566-tests/apps/settings/settings_boardcheck tspi:/tmp/
ssh tspi /tmp/settings_boardcheck status        # 或 brightness、audio
# 下面两个会断网，要用 nohup 在后台跑，并先放好定时恢复：
#   wrong-password <自己的 SSID>    用错误密码连接，应提示“密码错误”并恢复原网络
#   reconnect                       关闭 WiFi 8 秒后重新打开
```

## 约定

- 每次发布，`VERSION_CODE` 必须加 1。
- 网络名称来自外部，QML 里显示时必须用 `Text.PlainText`。
- 日志里不能出现密码：`WpaClient` 出错时只打印命令名。
