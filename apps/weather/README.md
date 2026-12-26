# 天气

显示当前城市的实时天气和未来 5 天预报，数据来自和风天气 v1 接口。目前只有默认城市（广州番禺）。

## 目录

| 位置 | 内容 |
|---|---|
| `src/weathercontroller.*` | `WeatherController`：唯一给界面用的 C++ 对象，也是唯一的测试接缝 |
| `src/qweatherclient.*` | 发请求：JWT 认证，不跟随跳转，日志只写状态码和路径 |
| `src/jwtsigner.*`、`src/credentials.*` | 签发 JWT（Ed25519，libcrypto）、读取凭据 |
| `src/currentweather.*`、`src/dailyforecast.*`、`src/condition.*` | 解析实时天气、每日预报、天气代码（图标和背景的分类） |
| `src/mockdata.*` | 内置的模拟数据 |
| `qml/`、`main.qml` | 界面 |
| `icons/` | 界面图标；`icons/weather/` 的文件名就是和风天气代码 |
| `tests/tst_weather.cpp` | 测试：本地假服务器，密钥现场生成；`tests/data/` 是去掉无关字段的真实响应 |

宿主机依赖：`libssl-dev`。

## 和风密钥

密钥不进仓库，也不进安装包。应用从 `<系统根目录>/config/weather/` 读取，用下面的命令放置，每个环境一次：

```bash
tools/weather-key.sh host   # 宿主机仿真
tools/weather-key.sh tspi   # 板子
```

没放时界面显示“缺少和风凭据”，格式不对时显示“和风凭据格式不对”。放好后 30 秒内自动恢复，不用重启应用。

每次提交前运行 `tools/weather-leak-check.py`，提交后再运行一次；上传前加上安装包的路径。

## 调试

看界面用模拟数据，不需要密钥和网络。场景有 `sunny`、`cloudy`、`rain`、`snow`、`haze`、`night`、`rain_night`、`snow_night`、`long_text`（最长的天气文字）：

```bash
PHONE_APPENV_PHONE_WEATHER_MOCK=snow_night tools/run-host.sh --scale 0.6 --launch com.xpang.weather --screenshot /tmp/shot.png
```

设置环境变量 `PHONE_WEATHER_HOST`（经 Launcher 启动时写成 `PHONE_APPENV_PHONE_WEATHER_HOST`）可以改用假服务器，例如 `http://127.0.0.1:9123`。这时不会读取真实密钥，要在应用数据目录的 `test-credentials/` 里放一对测试用的 `ed25519-private.pem` 和 `qweather.txt`。
