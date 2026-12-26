# 天气

显示当前城市的实时天气和未来 5 天预报，数据来自和风天气 v1 接口。可以在城市面板里切换城市，第一次启动是广州番禺。

“当前城市、历史城市、热门城市”的含义见仓库根目录的 `GLOSSARY.md`。

## 目录

| 位置 | 内容 |
|---|---|
| `src/weathercontroller.*` | `WeatherController`：唯一给界面用的 C++ 对象，也是唯一的测试接缝 |
| `src/qweatherclient.*` | 发请求：JWT 认证，不跟随跳转，日志只写状态码和路径 |
| `src/citystore.*` | 数据目录里的 `settings.ini`（当前城市）和 `weather.db`（SQLite：历史城市和天气缓存） |
| `src/city.*` | 城市资料和内置的热门城市 |
| `src/citysearch.*` | 联网搜索城市 |
| `src/requestgate.*`、`src/refreshpolicy.h` | 出错后还能不能请求；刷新和重试的间隔 |
| `src/citylistmodel.*`、`src/citytemperatures.*` | 城市面板的列表；列表里的温度 |
| `src/jwtsigner.*`、`src/credentials.*` | 签发 JWT（Ed25519，libcrypto）、读取凭据 |
| `src/currentweather.*`、`src/dailyforecast.*`、`src/condition.*` | 解析实时天气、每日预报、天气代码（图标和背景的分类） |
| `src/mockdata.*` | 内置的模拟数据 |
| `qml/`、`main.qml` | 界面 |
| `icons/` | 界面图标；`icons/weather/` 的文件名就是和风天气代码 |
| `tests/tst_weather.cpp` | 测试：本地假服务器，密钥现场生成；`tests/data/` 是去掉无关字段的真实响应 |

宿主机依赖：`libssl-dev`、`libqt5sql5-sqlite`。

## 和风密钥

密钥不进仓库，也不进安装包。先在本机的 `docs/app-specs/`（被 git 忽略）准备两个文件：

| 文件 | 内容 |
|---|---|
| `ed25519-private.pem` | PEM 格式（PKCS#8）的 Ed25519 私钥，公钥上传到和风控制台 |
| `qweather.txt` | 每行一个 `字段=值`，不加引号：`kid`（凭据 ID）、`sub`（项目 ID）、`host`（API Host，只写域名），可选 `iss`（开发者 ID） |

应用从 `<系统根目录>/config/weather/` 读取，用下面的命令放置，每个环境一次：

```bash
tools/weather-key.sh host   # 宿主机仿真
tools/weather-key.sh tspi   # 板子
```

没放时界面显示“缺少和风凭据”，格式不对时显示“和风凭据格式不对”。放好后 30 秒内自动恢复，不用重启应用。

每次提交前运行 `tools/weather-leak-check.py`，提交后再运行一次；上传前加上安装包的路径。

## 刷新、缓存和出错

打开应用时先显示缓存，再请求新数据。之后每 30 分钟、当地过零点时刷新，刷新期间一直显示旧数据。

| 情况 | 自动重试 | 有缓存时 | 没有缓存时 |
|---|---|---|---|
| 断网、10 秒超时、服务器出错 | 1、2、5 分钟后，之后每 30 分钟 | 照常显示 | 说明和“重试” |
| 429 | 30 分钟后 | 照常显示 | 说明和“重试” |
| 401、403 | 不重试，避免账号被冻结 | 照常显示，日期旁说明原因，可以点“重试” | 说明和“重试” |
| 缺少凭据、凭据格式不对 | 每 30 秒检查 | 照常显示，日期旁说明原因 | 说明 |
| 系统时间早于 2026-12-01 | 每 5 秒检查 | 按更新时的日期显示，并说明原因和更新时间 | 说明 |

- 数据超过 1 小时没更新时，日期旁显示“更新于 …”。
- 刷新和重试的时间按 `WeatherConfig::now` 判断，由每 30 秒一次的定时检查触发，所以最多晚 30 秒，测试也不用真的等。
- 手动重试后，自动重试重新从 1 分钟开始。
- 数据库损坏时改名成 `weather.db.bak`（只留最近一份），再建一个新的。磁盘满或目录不能写时照常显示天气，只是不保存。

## 切换城市

- 选了新城市后，界面淡出，但数据仍是原来城市的（`WeatherController::switching`），新数据到达后一起换掉。1.5 秒还没到就先显示缓存，没有缓存时显示加载中。旧城市的响应会丢弃。
- 列表温度每个城市单独请求，只请求看得见的行，最多同时 4 个，30 分钟内不重复。失败的行显示“--”，重试间隔和主界面一样，重新打开面板时从 1 分钟开始。
- 列表里不写更新时间，所以温度最多显示到 1 小时前的，再旧也显示“--”。
- 列表和搜索中任意一个遇到 401、403 后，两者都不再请求，直到主界面请求成功；遇到 429 停 30 分钟。
- 数据目录用不了时，历史城市和缓存只存在内存里。

## 搜索城市

- 输入时立即筛选历史和热门城市：中文匹配名称的任意部分；字母匹配名称或英文名（国内城市是拼音）中任意一个词的开头，不分大小写，忽略撇号和空格；热门城市还可以用拼音首字母。
- 停顿 0.4 秒后联网搜索，至少 2 个字母或 1 个汉字。国内城市排在前面，和已显示的城市重复的去掉。和风没有结果时返回 HTTP 400，不算出错。
- 拼音输入法里还没上屏的字母也参与筛选。注意：搜索框失去焦点时，输入法会把它变成汉字，所以面板关闭后忽略搜索框的变化（`CityPanel.qml`）。
- 选中搜索结果时另外查一次英文名，存进历史，以后可以用拼音找到；查不到不影响切换。

## 调试

看界面用模拟数据，不需要密钥和网络。场景有 `sunny`、`cloudy`、`rain`、`snow`、`haze`、`night`、`rain_night`、`snow_night`、`long_text`（最长的天气文字）：

```bash
PHONE_APPENV_PHONE_WEATHER_MOCK=snow_night tools/run-host.sh --scale 0.6 --launch com.xpang.weather --screenshot /tmp/shot.png
```

加上 `PHONE_APPENV_PHONE_WEATHER_PAGE=city` 会直接打开城市面板。

设置环境变量 `PHONE_WEATHER_HOST`（经 Launcher 启动时写成 `PHONE_APPENV_PHONE_WEATHER_HOST`）可以改用假服务器，例如 `http://127.0.0.1:9123`。这时不会读取真实密钥，要在应用数据目录的 `test-credentials/` 里放一对测试用的 `ed25519-private.pem` 和 `qweather.txt`，缓存也单独存在 `test-data/` 里。

## 资源占用

2026-12-26 在板子上测得（1.0.0，真实数据，停在主界面）：内存 PSS 约 73 MB，其中应用独占的约 42 MB；空闲时 CPU 约 0.2%（单核）。
