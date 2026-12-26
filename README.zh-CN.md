[English](README.md) | **简体中文**

# Qt Phone OS

基于 **Qt 5.15** 的嵌入式 Linux 类手机系统。Launcher 本身就是 Wayland 合成器：提供桌面、状态栏、Dock、多任务视图和应用商店。每个应用是独立的进程，通过自己部署的小型商店服务器安装。

目前在 **RK3566** 开发板（泰山派，Buildroot）上开发和验证。Launcher、SDK 和服务器都没有绑定这块芯片：只要是装了 Qt 5.15（QtQuick、QtWayland Compositor、QtRemoteObjects、Qt Virtual Keyboard）、显示栈能被 Qt 使用的 aarch64 或 x86_64 Linux 板子，理论上都可以移植。和板子相关的只有 `deploy/` 下的文件和工具链 preset。

- **屏幕**：1080×1240 竖屏，触摸输入（逻辑分辨率定义在 Launcher 的主题里）
- **技术栈**：Qt 5.15、CMake、FastAPI
- **构建 preset**：`host`（x86_64，在 WSLg 的窗口里运行，用于开发调试）和 `rk3566`（aarch64，为参考板子交叉编译）

## 功能

- 多页图标网格、毛玻璃 Dock、状态栏（时间、网络、电量）和底部手势条
- 带实时画面的多任务卡片；后台保活，数量上限可配置
- 内置应用商店：浏览、安装、更新、卸载；服务器地址可以在商店设置里修改
- 崩溃和启动超时处理，每个应用单独的滚动日志
- 软键盘（Qt Virtual Keyboard），应用和 Launcher 自己的输入框都能用
- 应用经 QtRemoteObjects 调用的系统服务：回桌面、打开其他应用、弹 Toast、读取系统信息
- 商店服务器带版本管理（默认每个应用每个架构保留最近 5 个版本），上传和下架需要 token

## 仓库结构

| 路径 | 内容 |
|---|---|
| `launcher/` | 合成器、桌面、商店界面、包管理、单元测试 |
| `sdk/` | `libphone-sdk`、`phone_add_app()` CMake 函数、共享 QML（`Phone.Sdk`）、IPC 定义 |
| `apps/` | 应用。`hello/` 是示例；`_template/` 是 `tools/new-app.py` 使用的模板 |
| `server/` | FastAPI 商店服务器（用 [uv](https://docs.astral.sh/uv/) 管理） |
| `tools/` | `phonepkg.py`（打包 / 校验 / 上传 / 下架）、`new-app.py`、`run-host.sh`、`tpk.py` |
| `deploy/` | 启动脚本、默认 `phone.conf`、EGLFS/KMS 配置 |
| `docs/` | `DESIGN.md`（总体设计）和 `adr/`（决策记录） |

## 编译

依赖：CMake ≥ 3.16、支持 C++17 的编译器，以及 Qt 5.15 开发包（Core、Gui、Network、Qml、Quick、Test、Wayland Compositor、Virtual Keyboard）。宿主机构建还需要 QML 模块 `qml-module-qtquick-layouts` 和 `qml-module-qt-labs-folderlistmodel`（屏幕键盘用到它们）。天气应用还需要 `libssl-dev` 和 `libqt5sql5-sqlite`；它的密钥不在仓库里，放置方法见 [`apps/weather/README.md`](apps/weather/README.md)。

### 宿主机（x86_64，用于开发）

```bash
cmake --preset host
cmake --build --preset host
ctest --preset host
```

宿主机的系统 Qt 通常没有 RemoteObjects 模块。这时系统服务 IPC 会自动关闭，`Phone::System` 编成桩。

### 目标设备（aarch64，交叉编译）

`rk3566` preset 需要 Buildroot 风格的工具链，位于 `/opt/tspi-rk3566-toolchain`。要适配别的板子，在 `CMakePresets.json` 里加一个 preset，指向你自己的工具链文件。

```bash
cmake --preset rk3566
cmake --build --preset rk3566
```

除了 Launcher，这一步也会为目标平台编译 `apps/` 下的所有应用。应用是自动发现的：`apps/<目录>/CMakeLists.txt` 都会被包含，以 `_` 或 `.` 开头的目录除外。

## 在宿主机上运行

```bash
tools/run-host.sh                                   # 在 WSLg 窗口里运行 Launcher，缩放 0.6
tools/run-host.sh --scale 0.6 --launch <应用 id>     # 启动后自动打开某个应用
```

仿真系统的根目录是 `build-host/sim`。用 host preset 编译的应用会放到 `build-host/sim/apps/`，自动出现在桌面上。窗口里用鼠标模拟触摸。

## 部署到设备

Launcher 期望设备上有这样的目录布局：

```
/opt/phone/
  bin/launcher
  share/phone.conf.default, share/eglfs-kms.json
  config/phone.conf      # 首次启动时由 phone.conf.default 生成
  apps/<id>/             # 已安装的应用（自动发现）
  data/<id>/             # 应用数据，更新时保留，卸载时删除
  logs/                  # launcher.log 和 <id>.log（超过 1 MiB 滚动）
```

1. 准备 Launcher 的文件：`cmake --install build-rk3566 --prefix <暂存目录>` 会生成 `bin/launcher`、`share/phone.conf.default` 和 `share/eglfs-kms.json`。
2. 把 `<暂存目录>` 里的内容用任意方式拷到设备的 `/opt/phone`。
3. 把 `deploy/S50phone` 安装成设备上的 `/etc/init.d/S50phone`（要有可执行权限）。它会在 Weston 在运行时先停掉它，设置 Qt 的 EGLFS/KMS 环境变量，在守护循环里运行 Launcher（崩溃后 1 秒自动重启），输出追加到 `/opt/phone/logs/launcher.log`。
4. 用 `/etc/init.d/S50phone start` 启动。使用 BusyBox 或 SysV 风格的 init 时，之后开机会自动运行。
5. 可选，配合设置应用：把 `deploy/S20phone-restore` 装到 `/etc/init.d/`（要有可执行权限），开机时恢复亮度、喇叭通路和音量。

设备上需要 Qt 5.15 运行库（带 EGLFS/KMS 平台插件和上面列出的模块）；如果保留中文界面文字，还需要带中文字形的字体。`share/eglfs-kms.json` 把输出固定在某个连接器和 1080×1240，换显示屏时需要修改。参考板子特有的注意事项（比如显示模式的限制）见 [`docs/DESIGN.md`](docs/DESIGN.md) §7。

### 配置

`/opt/phone/config/phone.conf` 是 INI 文件。缺失或非法的值会回落到默认值。

| 键 | 默认值 | 含义 |
|---|---|---|
| `[system] root` | `/opt/phone` | 应用、数据、日志、缓存所在的根目录 |
| `[system] logLevel` | `info` | `debug`、`info` 或 `warning` |
| `[store] serverUrl` | 无（随包的 `phone.conf.default` 是 `http://127.0.0.1:8000`） | 商店服务器，例如 `http://<server-ip>:8000`。也可以在商店的“设置”页修改，修改后会写回这个文件 |
| `[desktop] dock` | `system.store` | Dock 里的应用 id，逗号分隔，最多 4 个 |
| `[lifecycle] backgroundLimit` | `4` | 后台保活的应用数，超出时先停最近最少使用的 |
| `[lifecycle] startupTimeoutMs` | `10000` | 启动后这么久还没出窗口就算启动失败 |
| `[lifecycle] closeTimeoutMs`、`termTimeoutMs` | `3000` | 停止应用时：发出关闭请求后等多久再 SIGTERM，SIGTERM 后等多久再 SIGKILL |

## 新建应用

下面的命令是在**开发机（宿主机）上**编译和运行（`host` preset，x86_64，在 WSLg 窗口里运行），不会动设备。

```bash
tools/new-app.py com.example.notes "便签"                    # 从 apps/_template 生成 apps/notes
cmake --build --preset host                                  # 自动编进来
tools/run-host.sh --scale 0.6 --launch com.example.notes     # 在宿主机上打开 Launcher 窗口，并自动打开这个应用
```

应用是一个目录：`manifest.json`、图标和可执行文件，打包成 `.tpk`（tar.gz）。开发约定（版本号、数据目录、系统服务）见 [`apps/_template/README.md`](apps/_template/README.md)，包格式见 [`docs/DESIGN.md`](docs/DESIGN.md) §4。

### 把应用放到设备上

先用 `rk3566` preset 编译（`cmake --build --preset rk3566`），然后二选一：

- **直接拷贝**：暂存好的应用目录是 `build-rk3566/sim/apps/<应用 id>/`。把它放到设备的 `/opt/phone/apps/` 下，Launcher 会自动发现，不需要重启。
- **发布到商店服务器**，再在设备上的商店里安装：

  ```bash
  export PHONE_UPLOAD_TOKEN=<token>
  cmake --build --preset rk3566 --target <target>_upload    # 单个应用
  cmake --build --preset rk3566 --target upload             # 全部应用
  ```

  token 是你自己定的任意字符串，要和启动服务器时设置的 `PHONE_SERVER_TOKEN` 一致（见下文），否则上传会被拒绝（401）。

  服务器地址在 `phone.conf` 或商店的“设置”页里配置。设备要能通过网络访问到服务器。

## 商店服务器

需要 Python ≥ 3.12 和 uv。

```bash
cd server
uv sync
PHONE_SERVER_TOKEN=<自己定一个> ./run.sh      # 监听 0.0.0.0:8000
uv run pytest
```

把某个应用或某个版本从商店下架：

```bash
tools/phonepkg.py delete com.example.notes [versionCode]
```

上传和下架用同一个 `PHONE_UPLOAD_TOKEN`。全部配置见 [`server/README.md`](server/README.md)。token 不要提交到仓库。

## 文档

- [`docs/DESIGN.md`](docs/DESIGN.md)：总体设计和第一阶段范围
- [`docs/adr/`](docs/adr/)：架构决策记录
- [`apps/_template/README.md`](apps/_template/README.md)：应用开发约定
- [`server/README.md`](server/README.md)：商店服务器配置和接口用法

## 状态

第一阶段（Launcher、商店、生命周期、系统服务、服务器和工具）已经完成。暂不包含：锁屏、通知中心、设置应用、配网、包签名校验和推送式更新。

## 许可证

以 [MIT 许可证](LICENSE) 发布。Qt 本身有独立的许可证（LGPL/GPL/商业），如果要分发链接了 Qt 的二进制，请遵守 Qt 的许可条款。
