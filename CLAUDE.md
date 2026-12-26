# 类手机系统（RK3566 + Buildroot + Qt 5.15）

总体设计见 `docs/DESIGN.md`，关键决策见 `docs/adr/`。

## 开发板登录与调试

开发板为泰山派 RK3566，IP 是 `192.168.31.101`，通过 WiFi 连接，以 root 登录。SSH 服务端是 dropbear。

屏幕参数：
- 面板为 MIPI DSI 竖屏，分辨率 **1080×1240**，刷新率约 59 Hz。
- DRM 连接器名为 `DSI-1`，Qt 中的屏幕名为 `DSI1`，dpr 为 1。
- 触摸设备是 `touch_sub_dev`，通过 libinput 接入。
- UI 的逻辑分辨率也是 1080×1240，与物理分辨率 1:1。
- 板上还有两个输出：HDMI-A-1 未连接；Writeback-1 是虚拟输出，已通过 `deploy/eglfs-kms.json` 排除。

- 登录：`ssh tspi`。已配置密钥免密登录，`~/.ssh/config` 里有 `tspi` 这个别名。不要使用密码登录，也不要把密码写进任何文件。
- 传文件：`scp -O <本地文件> tspi:<路径>`。dropbear 没有 sftp-server，所以必须加 `-O`。
- 部署 Launcher：
  ```bash
  cmake --build --preset rk3566
  ssh tspi '/etc/init.d/S50phone stop'
  scp -O build-rk3566/launcher/app/launcher tspi:/opt/phone/bin/
  ssh tspi '/etc/init.d/S50phone start'
  ```
- 部署应用：应用构建后输出到 `build-rk3566/sim/apps/<id>/`。部署命令为 `scp -O -r build-rk3566/sim/apps/<id> tspi:/opt/phone/apps/`，Launcher 会自动发现新应用，不需要重启。
- 调试参数：`launcher --launch <appId>` 让 Launcher 启动后自动打开指定应用。
- 日志：Launcher 自己的日志在 `ssh tspi 'tail -50 /opt/phone/logs/launcher.log'`。每个应用的 stdout/stderr 在 `/opt/phone/logs/<appId>.log`，单文件上限 1 MiB，滚动后旧内容在 `.log.1`，每次启动和退出都会写一行 `===` 记录（退出时写退出码或信号）。应用崩溃时 SDK 会在应用日志里打印 `*** phone-sdk: fatal signal` 和调用栈（Qt/系统库带符号名，应用自身的帧只有偏移，可以用宿主机上未 strip 的构建产物加 addr2line 解析）。系统日志在 `/var/log/messages`。
- 前台调试运行：先执行 `S50phone stop`，再按 `deploy/S50phone` 里的方式设置好环境变量，然后用 `timeout` 运行 `/opt/phone/bin/launcher`。可以加上 `QT_LOGGING_RULES="qt.qpa.*=true;qt.scenegraph.general=true"` 打开详细日志。
- 远程模拟操作：板子上没法远程触摸。可以临时在 `main.qml` 里加 `Timer` 来触发操作（比如 `screen.goHome()`、`multitask.shown = true`），编一个临时 Launcher 放到 `/tmp` 前台运行，配合 `--launch`、`--screenshot` 看效果，测完把代码还原。需要真实手势的验证请用户在板子上操作。
- 远程查看画面：运行 `launcher --screenshot /tmp/shot.png`，4 秒后会把画面存成 PNG，再用 `scp -O tspi:/tmp/shot.png .` 拉回本地查看。
- 显示状态：`mount -t debugfs none /sys/kernel/debug`（如果还没挂载），然后 `cat /sys/kernel/debug/dri/0/summary`。

### 板子上的约束（违反会出问题）

- **DSI 面板被关闭后无法重新点亮。** 只要 CRTC 被 disable 过，屏幕就会一直黑屏，只能重启板子恢复。所以：
  - `/etc/init.d/S49weston` 的权限必须保持 644。注意 rcS 不检查执行位，它是靠执行失败来跳过这个脚本的。
  - 不要设置 `QT_QPA_EGLFS_ALWAYS_SET_MODE`。
  - 不要在系统运行中启动 weston 或 modetest。
- **WiFi 配置。** 在 `/etc/network/interfaces.d/wlan0` 中：
  - 不能加 `auto`，否则开机时会和 WiFi 驱动加载发生竞争。
  - `wpa-conf` 必须直接指向 `/etc/wpa_supplicant.conf`，因为 wpa_supplicant 2.10 保存配置时会把软链接替换掉。
  
  新增网络用 `wpa_cli`，最后执行 `save_config`。不要使用 `/usr/bin/wifi-connect.sh`，它会把配置写到 `/tmp`。
- **重启板子。** 执行 `ssh tspi 'sync; (sleep 1; reboot) >/dev/null 2>&1 &'`，然后轮询 `ssh -o ConnectTimeout=3 tspi true`，大约 30 秒后能重新连上。

## Host（WSL）运行

- 构建并测试：`cmake --preset host && cmake --build --preset host && ctest --preset host`
- 运行：`tools/run-host.sh`。它以 WSLg 窗口方式运行（xcb，缩放 0.6），模拟用的根目录是 `build-host/sim`。
- 宿主机需要 `qml-module-qtquick-layouts` 和 `qml-module-qt-labs-folderlistmodel`，因为应用内的软键盘依赖它们。
- 宿主机的系统 Qt 没有 RemoteObjects：CMake 检测不到时自动关闭系统服务 IPC（Launcher 不起服务，SDK 的 `Phone::System` 编成桩，调用一律失败），`tst_systemservice` 也不编。IPC 的测试在板子上跑（见下面“核心库测试也可以在板子上跑”），比如 `cmake --build build-rk3566-tests --target tst_systemservice`。
- 交叉编译器输出的是中文（“错误：”）。过滤构建日志时不要只匹配 `error`，最好直接看构建的退出码。
- 应用启动时打印 `qtvirtualkeyboard currently is not supported at client-side` 只是警告，可以忽略（ADR 0008）。

## 新建应用

- 新应用一律从模板生成：`tools/new-app.py <id> <显示名> [--dir 目录名]`。脚本会把 `apps/_template` 复制到 `apps/<目录名>`（默认取 id 的最后一段），并替换 id、名称和 target。开发约定见模板里的 `README.md`。
- 顶层 CMake 会自动发现 `apps/*/CMakeLists.txt`，跳过 `_` 和 `.` 开头的目录，所以不需要手动改 CMake。
- 改模板后要跑 `cd server && uv run pytest tests/test_new_app.py`：它会生成一个应用，单独编译，再用 phonepkg 校验。

## 设置应用（`apps/settings`）

- 直接访问 wpa_supplicant、PulseAudio 和背光，不走 IPC（ADR 0010）。宿主机要装 `libwpa-client-dev libpulse-dev libasound2-dev`。宿主机上 WiFi 和背光是假的（`FakeSupplicant`），声音是真的。
- 直接打开某一页截图：启动 Launcher 时设环境变量 `PHONE_APPENV_PHONE_SETTINGS_PAGE=wifi|info|author|password`，配合 `--launch com.xpang.settings --screenshot`。
- 真机检查工具 `settings_boardcheck`，用法见 `apps/settings/README.md`。改 WiFi 代码后，断网类测试要先在板子上用 `nohup` 放一个定时恢复（还原 `/etc/wpa_supplicant.conf` 并重启），因为板子只能通过 WiFi 登录。
- `SELECT_NETWORK` 会禁用其他所有网络。`SAVE_CONFIG` 之前必须先重新启用它们，否则重启后可能连不上网。

## 语音助手（`apps/assistant`）

- 对接小智，在应用进程内作为 MCP 服务端直接控制外设（ADR 0011）。宿主机要装 `libopus-dev libqt5websockets5-dev libpulse-dev libasound2-dev`。外设配置、调试变量和真机检查工具的用法见 `apps/assistant/README.md`。
- 板子上 PulseAudio 不能在放音设备还开着时启动录音，录音流会停在 PREPARED。录音要直接用 ALSA `hw:0,0`，48 kHz、双声道，麦克风只在左声道。
- 用户只能使用 `src/pinmap.cpp` 白名单里的引脚。GPIO3_C1 是屏幕复位脚，不要在任何测试里操作它。没有用户确认，也不要切换排针上的引脚，因为上面可能接着东西。
- 真实后端启动时会用板子的网卡地址连接官方服务器。只看界面时，加上 `PHONE_APPENV_PHONE_ASSISTANT_BACKEND=mock`。

## 天气（`apps/weather`）

- 数据来自和风 v1 接口（不要用 v7，2027-06-01 停用）。结构、调试变量和出错处理见 `apps/weather/README.md`，用语见 `GLOSSARY.md`。宿主机要装 `libssl-dev libqt5sql5-sqlite`。
- **密钥不得泄露**：和风私钥、JWT、`kid`、`sub`、`iss` 和 API Host 不进仓库、安装包、日志、界面、截图和命令行参数。源文件在被 git 忽略的 `docs/app-specs/`，用 `tools/weather-key.sh host|tspi` 放到 `<系统根目录>/config/weather/`，每个环境一次。
- 每次提交前后运行 `tools/weather-leak-check.py`，上传前加上安装包路径。不通过就停下，不要上传。
- 看界面用 `PHONE_APPENV_PHONE_WEATHER_MOCK=<场景>`，不需要密钥和网络；加 `PHONE_APPENV_PHONE_WEATHER_PAGE=city` 直接打开城市面板。
- 磁盘慢时 `tst_weather` 要几分钟（SQLite 每次写入都等落盘）。把临时目录放到内存里只要约 30 秒：`TMPDIR=/dev/shm ctest --preset host -R tst_weather`。
- 板子断电后冷启动时，系统时间从 2017 年开始，联网对时后才正确；`reboot` 不会重现。要测试对时前的表现，先停 `S49chronyd` 再用 `date -s` 改时间，测完改回来并启动它。

## 服务器与打包（`server/`、`tools/phonepkg.py`）

- Python 环境用 uv 管理，在 `server/` 下执行 `uv sync`；测试是 `cd server && uv run pytest`。
- 启动：`PHONE_SERVER_TOKEN=<token> server/run.sh`，默认监听 8000。其他配置见 `server/README.md`。
- 上传：设置环境变量 `PHONE_UPLOAD_TOKEN`，然后 `cmake --build --preset rk3566 --target upload`。token 不能写进仓库或 CMake 缓存。
- 下架：`tools/phonepkg.py delete <id> [versionCode] [--arch ...]`，同样用 `PHONE_UPLOAD_TOKEN`。服务器每个应用每个架构只保留最近 5 个版本（`PHONE_SERVER_KEEP_VERSIONS`），比这些都旧的 versionCode 上传会得到 409。
- 板子访问服务器：WSL 是 NAT 网络，板子直接访问不到。运行 `tools/store-tunnel.sh [本机端口] [板子端口]` 建立 SSH 反向隧道，板子的 `phone.conf` 里写 `serverUrl=http://127.0.0.1:8000`。
- 远程打开商店截图：`launcher --launch system.store --screenshot /tmp/shot.png`。
- 商店的“设置”页可以改服务器地址，保存时只改写 phone.conf 里 `[store] serverUrl` 那一行，并立即生效。宿主机缺少键盘依赖的模块时，Launcher 照常运行，只是没有软键盘（会打印 `virtual keyboard unavailable`）。
- 核心库测试也可以在板子上跑，用来验证和 busybox 有关的行为：`cmake --preset rk3566 -B build-rk3566-tests -DPHONE_BUILD_TESTS=ON -DPHONE_BUILD_APPS=OFF`，构建 `tst_xxx` 后用 scp 传到板子的 /tmp 运行。
- 板子上的 tar 是 busybox 版本，行为和 GNU tar 不同（例如列出文件时会去掉 `../`）。不要用 tar 的输出做安全检查，见 ADR 0003。
- `tools/tpk.py` 是包格式的唯一 Python 实现，规则要和 `launcher/core/appmanifest.cpp` 保持一致。

## Agent skills

### Issue tracker

Issues live as local markdown files under `.scratch/<feature>/`. See `docs/agents/issue-tracker.md`.

### Triage labels

Default five-role vocabulary (`needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`). See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: root `GLOSSARY.md` + `docs/adr/`. See `docs/agents/domain.md`.

