# 语音助手

按住说话，对接小智（xiaozhi）服务器，并把开发板的外设通过 MCP 提供给大模型控制。应用 id 为 `com.xpang.assistant`。直接访问硬件，不走 IPC，见 [ADR 0011](../../docs/adr/0011-assistant-device-mcp.md)。

## 使用

1. 打开应用。第一次使用时显示激活码：登录 [xiaozhi.me](https://xiaozhi.me)，在控制台添加设备并输入激活码。
2. 按住按钮说话，松开结束，上滑超过 150 px 后松开取消。不足 0.5 秒会被丢弃，最长 60 秒。
3. 右上角齿轮：深色模式、OTA 地址、外设列表和“重新加载配置”。

## 配置外设

配置文件在 `/opt/phone/data/com.xpang.assistant/peripherals.json`，首次启动时生成。更新应用时保留，**卸载应用时会删除**。修改后点设置页里的“重新加载配置”，不需要重启应用。

```bash
scp -O tspi:/opt/phone/data/com.xpang.assistant/peripherals.json .
# 编辑后传回去
scp -O peripherals.json tspi:/opt/phone/data/com.xpang.assistant/
```

写错的条目不会启用，原因显示在设置页，其他条目不受影响。

```json
{
  "builtin": { "rgb_led": true, "volume": true, "brightness": true },
  "devices": [
    { "id": "desk_led", "name": "台灯", "type": "gpio_out", "pin": "GPIO3_A1" },
    { "id": "relay", "name": "继电器", "type": "gpio_out", "pin": "GPIO3_A3", "active_low": true, "on_exit": "off" },
    { "id": "door", "name": "门磁", "type": "gpio_in", "pin": "GPIO3_A2", "pull": "up", "active_low": true,
      "on_text": "关着", "off_text": "开着" },
    { "id": "fan", "name": "风扇", "type": "pwm", "pin": "GPIO3_B1", "frequency_hz": 1000 },
    { "id": "arm", "name": "舵机", "type": "servo", "pin": "GPIO3_B2" },
    { "id": "light", "name": "光照传感器", "type": "i2c", "bus": 2, "address": "0x23",
      "commands": [ { "name": "read", "description": "读取光照", "write": "10", "delay_ms": 180,
                      "read": 2, "format": "u16be", "scale": 0.8333, "unit": "lx" } ] }
  ]
}
```

所有类型都有的字段：

| 字段 | 说明 |
|---|---|
| `id` | 必填。小写字母、数字、下划线。对应的 MCP 工具名是 `self.<id>` |
| `name` | 必填。显示名，大模型也靠它判断用户说的是哪个外设 |
| `type` | 必填。见下表 |
| `description` | 可选。补充说明，会告诉大模型，例如“放在客厅” |

| `type` | 字段（括号里是默认值） |
|---|---|
| `gpio_out` | `pin`；`active_low`（false）：低电平为打开；`initial`：`on` 或 `off`，每次启动时设置，不写则保持原状；`on_exit`（keep）：`off` 表示退出应用时关闭 |
| `gpio_in` | `pin`；`active_low`（false）；`pull`（none）：`up`、`down`、`none`；`on_text`（触发）、`off_text`（未触发） |
| `pwm` | `pin`；`frequency_hz`（1000）；`initial`：0–100；`on_exit` |
| `servo` | `pin`；`min_us`（500）、`max_us`（2500）、`max_angle`（180）；`initial`：角度；`on_exit` |
| `i2c` | `bus`：2 或 3；`address`：7 位地址，写成字符串 `"0x23"`；`commands` |
| `spi` | `mode`（0）；`speed_hz`（1000000）；`commands`。固定使用 spidev3.0 |
| `uart` | `baud`（9600）；`commands`。固定使用 UART3（/dev/ttyS3），8N1 |

`commands` 里每条命令依次执行：写 → 等待 → 读 → 换算。

| 字段 | 说明 |
|---|---|
| `name`、`description` | 命令名（规则同 `id`）和说明 |
| `write` | 十六进制字节，例如 `"01 FF"`，最多 64 字节 |
| `write_text`、`timeout_ms`（1000） | 只用于 `uart`：写文本；等待回复的时间 |
| `delay_ms`（0） | 写完到读之间的等待，最长 2000 |
| `read`（0） | 读取的字节数，最多 64 |
| `format`（hex） | `u8` `i8` `u16be` `u16le` `i16be` `i16le` `u32be` `u32le` `i32be` `i32le` `hex` `text` |
| `scale`（1）、`offset`（0）、`unit` | 结果 = 数值 × scale + offset，再加单位 |

需要校准算法的芯片（例如 BME280）不能用这种方式读取。

### 可用的引脚

引脚写法和引脚图一致。括号里是排针编号。

- GPIO：GPIO1_A4（7）、GPIO3_A1（11）、GPIO3_A2（13）、GPIO3_A3（15）、GPIO3_A4（16）、GPIO3_A5（18）、GPIO3_A6（22）、GPIO3_A7（26）、GPIO3_B0（29）、GPIO3_C2（31）、GPIO3_C3（36）、GPIO0_B7（37）、GPIO3_B3（38）、GPIO3_B4（40）
- GPIO 或 PWM：GPIO3_C4（12）、GPIO3_B1（33）、GPIO3_B2（35）

其他引脚一律拒绝。引脚电平是 3.3 V，**不能接 5 V 信号**；引脚也带不动电机、灯带等负载，要经过三极管、MOS 管或继电器模块。外设的开关由大模型决定，没有二次确认，不要接有危险的负载。

## 目录

| 路径 | 作用 |
|---|---|
| `main.qml`、`qml/` | 界面。颜色和尺寸在 `Theme.qml` |
| `src/backend` | 界面用的接口和录音时长规则；`voicebackend` 是真实后端，`mockbackend` 是模拟后端 |
| `src/otaclient`、`src/xiaozhiclient` | 激活和连接参数；WebSocket 协议 |
| `src/mcpserver` | MCP 服务端，支持 2024-11-05 和 2026-07-28 两个版本 |
| `src/peripheralmanager`、`src/peripheral` | 读配置、执行工具调用；各类外设 |
| `src/boardio` | 硬件访问接口：`realboardio.cpp` 是真板，`fakeboardio.cpp` 是仿真 |
| `src/pinmap` | 允许使用的引脚。换板子或改设备树时要同步修改 |
| `src/audioio` | ALSA 录音、PulseAudio 播放 |

## 调试

环境变量要加 `PHONE_APPENV_` 前缀传给 Launcher：

| 变量 | 作用 |
|---|---|
| `PHONE_ASSISTANT_BACKEND` | `mock` 或 `real`。板子默认 real，宿主机默认 mock；宿主机选 real 时外设仍是假的 |
| `PHONE_ASSISTANT_STATE` | 模拟后端固定在某个状态：`idle` `chat` `recording` `recognizing` `replying` `error` `activation`，或 `tour` 轮流播放 |
| `PHONE_ASSISTANT_PAGE` | `settings` 直接打开设置页 |

```bash
PHONE_APPENV_PHONE_ASSISTANT_STATE=tour tools/run-host.sh --scale 0.6 --launch com.xpang.assistant
```

## 测试

宿主机依赖：`libopus-dev libqt5websockets5-dev libpulse-dev libasound2-dev`。

```bash
ctest --preset host -R tst_assistant
```

真机检查工具：

```bash
cmake --preset rk3566 -B build-rk3566-tests -DPHONE_BUILD_TESTS=ON
cmake --build build-rk3566-tests --target assistant_boardcheck
scp -O build-rk3566-tests/apps/assistant/assistant_boardcheck tspi:/tmp/
ssh tspi /tmp/assistant_boardcheck mic      # 或 ssl、tone、turns（快速录放 5 轮）、led、query（只读音量和亮度）
```

## 约定

- 每次发布，`VERSION_CODE` 必须加 1。
- 录音不要改回 PulseAudio：板子上放音设备还开着时，PulseAudio 的录音流不会启动，一帧都收不到。
- 服务器返回的 token 只放在内存里，不写文件，也不打印。
- 对话文字来自服务器，QML 里显示时必须用 `Text.PlainText`。
- 用户取消或打断的一轮，要拒绝迟到的工具调用。
