# 类手机系统 设计方案（第一阶段）

> 状态：已定稿（2026-12-18）。各项决策的理由见 `docs/adr/`。

## 1. 平台

| 项 | 取值 |
|---|---|
| SoC | RK3566（Mali-G52，aarch64） |
| OS | Buildroot，根文件系统可写，busybox tar 支持 `-z` |
| 工具链 | `/opt/tspi-rk3566-toolchain`（GCC 13.4，`aarch64-buildroot-linux-gnu-`） |
| CMake 工具链文件 | `/opt/tspi-rk3566-toolchain/share/buildroot/toolchainfile.cmake` |
| Qt | 5.15.11（含 QtQuick、QuickControls2、WaylandCompositor、RemoteObjects、VirtualKeyboard） |
| 屏幕 | 1080×1240 竖屏，电容触摸 |
| 网络 | 由系统预先配好；以后由配网应用负责 |

构建：CMake，用 `CMakePresets.json` 定义两个 preset：
- `host`：x86_64，在 WSLg 上调试
- `rk3566`：交叉编译

板级能力（电池、背光、按键）抽象成接口，host 构建用假数据实现。

## 2. 总体架构

```
┌──────────────────────────── Launcher 进程 (/opt/phone/bin/launcher) ────────────────────────────┐
│ QML: WaylandCompositor ── 桌面 / 状态栏 / 手势条 / 多任务 / 商店页面 / 崩溃提示                   │
│ C++: AppRegistry  PackageManager  StoreClient  AppLifecycle  SystemService(QtRO host)  Theme      │
└───────▲──────────────────────────────▲─────────────────────────────────────────▲──────────────┘
        │ Wayland (xdg-shell)          │ QtRemoteObjects local:phone.system        │ HTTP
   ┌────┴─────┐                  ┌─────┴─────┐                            ┌──────┴────────┐
   │ 应用进程 │ … (≤4 个后台)    │ libphone-sdk │                          │ FastAPI 服务器 │
   └──────────┘                  └───────────┘                            └───────────────┘
```

- **Launcher 本身就是 Wayland 合成器**（QtWaylandCompositor + QML）。系统中不运行 Weston。
- 板子上的 QPA 用 `eglfs`（`QT_QPA_EGLFS_INTEGRATION=eglfs_kms`）；在 PC 上 Launcher 是 WSLg 里的一个普通窗口。
- 每个应用是独立进程，作为 Wayland 客户端运行（`QT_QPA_PLATFORM=wayland`，由 Launcher 设置 `WAYLAND_DISPLAY`）。

## 3. Launcher 模块

| 模块 | 职责 |
|---|---|
| `Theme`（QML 单例） | 颜色、圆角、尺寸、动画曲线。逻辑分辨率 1080×1240；桌面网格的行数按屏幕高度减去状态栏、页码点、Dock、手势条后计算（目前是 4 列 × 3 行） |
| `BoardStatus` | 板级状态（电池、网络、背光）的接口。真板子上用 `SysfsBoardStatus`，读 `/sys/class/{power_supply,net,backlight}` 和 `/proc/net/wireless`，每 5 秒轮询一次：operstate 为 `up` 的网卡才算连上，优先显示 WiFi，信号按 dBm 分成 0–3 格；设置背光时不低于 5%，也不碰 `bl_power`。宿主机仿真用 `FakeBoardStatus`，数据会自己变化 |
| `AppRegistry` | 扫描 `/opt/phone/apps/*/manifest.json`，提供应用列表模型；内置应用（商店，id `system.store`）以虚拟条目注入，安装目录里占用内置 id 的应用被忽略 |
| `PackageInstaller` | 下载到 `cache/downloads` → 校验 SHA256 → 读 tar 头检查路径和链接 → 解压到 `apps/.staging/<id>` → 校验 manifest（id/arch/minSystemVersion/versionCode/exec）→ fsync 文件内容 → 原子替换（已有旧版本时先挪开，失败挪回）→ fsync `apps/` → 刷新注册表。卸载、更新见工单 05 |
| `PackageManager` | 安装、更新、卸载的入口：要动的应用在运行时先经 `AppLifecycle::stop()` 停掉（xdg close → SIGTERM → SIGKILL，超时见 `phone.conf`），操作期间禁止启动它；卸载删除 `apps/<id>` 和 `data/<id>` |
| `StoreClient` | 访问服务器 REST 接口，作为商店页面的模型（安装状态、进度、失败原因）；服务器地址来自 `phone.conf` 的 `[store] serverUrl`。商店设置页经 `saveServerUrl()` 修改地址：校验（`PhoneConfig::normalizeServerUrl`，可省略 `http://`）→ 只改写 phone.conf 里那一行（注释保留）→ 清空列表并从新地址刷新 → 同步给系统服务的 `serverUrl`。`testConnection()` 用未保存的地址请求列表接口 |
| `AppLifecycle` | 用 QProcess 启动应用，把进程（pid）和 Wayland surface 对应起来；维护最近使用顺序，对 QML 暴露 `runningApps` / `runningWindows`（多任务卡片的数据源，停止中的不列出）；后台应用（有窗口、非前台、非停止中）超过上限时按 LRU 停掉；处理崩溃和启动超时；记录日志 |
| `SystemService` | QtRemoteObjects 服务端（`local:phone.system`），接口见 `sdk/ipc/phonesystem.rep`：`requestHome`、`launchApp` 只接受前台应用的调用；`showToast` 任何应用都可以调用；系统信息是只读属性。内置应用的打开、回桌面、Toast 通过信号交给界面处理。只在找到 QtRemoteObjects 时编译（宿主机没有） |
| QML 界面 | 状态栏（时间 / 网络 / 电量，只在桌面、商店、多任务上显示；没有电池时显示插头）、多页图标网格（左右翻页 + 页码点）、毛玻璃 Dock（`[desktop] dock` 配置，默认是商店，Dock 里的应用不在网格里重复出现）、底部手势条、多任务卡片、商店页面（含设置子页：服务器地址）、Toast 提示、软键盘（Launcher 自己的输入框用，Loader 加载 `KeyboardPanel.qml`，缺键盘依赖时不影响桌面） |

### 3.1 交互

- **回到桌面**：从底部手势条上滑。上滑后停住 → 进入多任务界面。
- **多任务**：卡片横向排列，最近使用的在最左，卡片显示应用窗口的实时画面（同一 surface 的第二个 `WaylandQuickItem`，不接收输入）。点卡片切回应用，上划卡片关闭应用（先 xdg close，超时后 SIGTERM，再超时 SIGKILL），点空白处回到桌面。内置商店不出现在多任务里。手势条在桌面上也显示，桌面上也能进入多任务。
- **后台**：应用退到后台后继续运行，上限可配置（`[lifecycle] backgroundLimit`，默认 4 个，不含前台应用和还没出窗口的应用），超出时关掉最久未使用的。
- **再次点击图标**：如果应用已在运行，切回它已有的窗口，不会启动第二个实例。
- **崩溃**：非零退出码或被信号终止，而且不是 Launcher 主动停止的（上划关闭、LRU 淘汰、更新卸载、启动超时），就算崩溃。处理方式：移除窗口，回到桌面，弹出 Toast“xxx 已停止运行”；后台应用崩溃也提示。stdout/stderr 由 Launcher 从管道读出，写入 `/opt/phone/logs/<id>.log`（单文件上限 1 MiB，只保留一份滚动旧文件 `.log.1`，每次启动和退出都写一行 `===` 记录）。
- **启动超时**：启动后 `[lifecycle] startupTimeoutMs`（默认 10 秒）内没有创建窗口 → 判定启动失败，SIGKILL 杀掉进程，弹出 Toast“xxx 启动失败”。
- **卸载**：长按图标 → 卸载。商店里可以对应用做更新和卸载。

### 3.2 视觉

类 iOS 的设计语言：圆角图标网格、毛玻璃 Dock、弹性动画。图标、壁纸、字体都用自制或开源素材，不使用 Apple 的素材，每个素材的来源登记在 `docs/ASSETS.md`。圆角图标和毛玻璃用自写的 ShaderEffect 实现（宿主机没有 QtGraphicalEffects）。

## 4. 应用模型

### 4.1 包格式 `.tpk`（即 tar.gz）

```
manifest.json
icon.png
bin/<exec>
lib/           (可选，应用私有 .so，启动时加入 LD_LIBRARY_PATH)
res/           (可选)
```

### 4.2 manifest.json

```json
{
  "id": "com.xpang.hello",
  "name": "Hello",
  "version": "1.0.0",
  "versionCode": 1,
  "exec": "bin/hello",
  "icon": "icon.png",
  "arch": "aarch64",
  "minSystemVersion": 1,
  "description": "示例应用"
}
```

- `id`：反向域名格式，同时也是安装子目录的名字。只允许 `[a-z0-9_.]`。
- `arch`：`aarch64` 或 `x86_64`。
- `versionCode`：整数，商店判断是否有更新只看它。
- `exec`：Launcher 按 pid 把 Wayland 窗口对应到应用，所以 exec 启动的进程必须就是创建窗口的进程。如果用包装脚本，最后要用 `exec` 替换成真正的程序，否则窗口会被忽略，并在启动超时后被判定为启动失败。
- 预留字段（第一阶段忽略）：`permissions`、`signature`。

### 4.3 设备上的目录布局

```
/opt/phone/
  bin/launcher
  qml/                 # SDK 共享 QML 组件
  config/phone.conf    # 服务器地址、后台上限、日志级别…
  config/weather/      # 和风密钥，只有所有者能读；用 tools/weather-key.sh 放置，更新和卸载应用都不动它
  apps/<id>/           # 应用程序本体（更新时整体替换）
  apps/.staging/       # 安装过程中的临时目录
  data/<id>/           # 应用数据（更新时保留，卸载时删除）
  logs/<id>.log
  cache/downloads/
```

### 4.4 应用的运行环境

Launcher 启动应用时设置以下环境变量：

| 变量 | 值 |
|---|---|
| `WAYLAND_DISPLAY` | Launcher 创建的 socket |
| `QT_QPA_PLATFORM` | `wayland` |
| `QT_IM_MODULE` | `qtvirtualkeyboard`（应用自带软键盘，见 ADR 0008） |
| `PHONE_APP_ID` | 应用 ID |
| `PHONE_APP_DIR` | `/opt/phone/apps/<id>` |
| `PHONE_APP_DATA` | `/opt/phone/data/<id>` |
| `LD_LIBRARY_PATH` | 依次为 `<app>/lib`、`/opt/phone/lib` |
| `PHONE_APPENV_<NAME>` | Launcher 环境中带此前缀的变量去掉前缀后传给应用（调试用，可覆盖上面的值） |
| `QML2_IMPORT_PATH` | `/opt/phone/qml` |

工作目录是 `PHONE_APP_DIR`。应用链接系统里的 Qt 5.15，不自带 Qt 库。

### 4.5 libphone-sdk（静态库，编进每个应用）

- 封装 QtRemoteObjects 客户端 `Phone::System`（`.rep` 接口），第一阶段只有：
  - `requestHome()`
  - `launchApp(id)`
  - `showToast(text)`
  - 系统信息（`systemVersion`、`serverUrl` 只读，`available` 表示是否已连上服务）
- 调用都是异步的，返回 `Phone::Reply`：结束时发 `finished(ok, error)`，然后自行释放。还没连上服务时，会等连上再发；超时（默认 3 秒）还没有结果就以失败结束，不会卡住应用。调用方身份取自 `PHONE_APP_ID`。
- C++ 里用 `Phone::Application::system()`，QML 里用上下文属性 `phoneSystem`，例如 `phoneSystem.showToast("hi").finished.connect(function (ok, error) { … })`。
- `PhoneApp.cmake`：
  - `phone_add_app(<target> MANIFEST … ICON …)` → 生成 `phone_package` 和 `upload` 两个目标
  - 实际打包和上传由 `tools/phonepkg.py` 完成，它也可以单独运行
- 共享 QML 组件（`import Phone.Sdk 1.0`，编进 SDK 的 qrc）：AppWindow（内置 InputPanel 软键盘；内容区避开底部手势条和键盘，键盘停在手势条上方）。
- SDK 默认设置 `QSG_RENDER_LOOP=basic`（ADR 0009），并安装崩溃处理函数：致命信号时把调用栈写到 stderr（进 `logs/<id>.log`），再按原信号退出。
- SDK 用静态库：应用除系统 Qt 外不依赖任何共享库，host 仿真也无需部署 SDK。例外：设置和语音助手用到系统的 PulseAudio、ALSA 等库（ADR 0010、0011），天气用系统自带的 libcrypto 签发和风的 JWT（Ed25519，Qt 没有提供）。

## 5. 服务器（`server/`，FastAPI）

- 存储：元数据放 SQLite，包文件放在 `storage/<id>/<versionCode>/<arch>.tpk`。每个应用在每个架构上保留 versionCode 最大的 5 个版本（`PHONE_SERVER_KEEP_VERSIONS` 可配置），上传后清理更旧的，元数据和文件一起删；比保留版本都旧的上传返回 409。
- 接口：

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/api/v1/apps?arch=aarch64` | 每个应用的最新版本：manifest 字段 + size + sha256 + iconUrl |
| GET | `/api/v1/apps/{id}?arch=` | 应用详情：该架构的最新版本（字段同列表项），加上 `versions`：该架构的版本历史，新的在前，每项 `versionCode`、`version`、`size`、`sha256`、`uploadedAt`（ISO 8601）、`downloadUrl` |
| GET | `/api/v1/apps/{id}/icon[?arch=]` | 图标（取自包内；不传 arch 时用最新上传的那个架构） |
| GET | `/api/v1/apps/{id}/download?arch=&versionCode=` | 下载包（不传 versionCode 时下载最新版） |
| POST | `/api/v1/apps` | multipart 上传 `.tpk`，需要 `Authorization: Bearer <token>`；服务端解析 manifest；versionCode 重复时拒绝，`?force=1` 可以覆盖 |
| DELETE | `/api/v1/apps/{id}[/{versionCode}][?arch=]` | 下架某个版本或整个应用，需要 token；不传 arch 时删所有架构。成功 204，不存在 404。`phonepkg.py delete` 封装了它 |

- 列表和详情返回的 `iconUrl`、`downloadUrl` 是绝对地址，按请求的 Host 生成；`downloadUrl` 带 `versionCode`，固定指向这一项的版本，刷新列表后服务器再上传新版也不会让 sha256 对不上；另有 `size`、`sha256`、`signature`（第一阶段恒为 null）。
- 包格式的解析和校验由 `tools/tpk.py` 实现，服务器和 phonepkg 共用。
- 安全：只在局域网使用，SHA256 做完整性校验，上传要求 token；协议里预留 `signature` 字段。
- 设备端：只在商店里手动刷新和更新，不做推送。

## 6. 开发工作流

```bash
cmake --preset rk3566 && cmake --build --preset rk3566 --target upload   # 应用：编译 + 打包 + 上传
# 板子上：商店 → 刷新 → 安装/更新
```

PC 仿真：

```bash
cmake --preset host && cmake --build --preset host
./build-host/launcher/launcher --scale 0.6   # WSLg 窗口，逻辑分辨率 1080×1240，鼠标当触摸
```

服务器同时提供 x86_64 和 aarch64 两种包。

新应用：`tools/new-app.py <id> <显示名>` 从 `apps/_template` 生成。模板包含 AppWindow 界面、一个注册给 QML 的 C++ 后端类（数据写在 dataDir），以及写明开发约定的 README。顶层 CMake 自动发现 `apps/*/CMakeLists.txt`（跳过 `_` 和 `.` 开头的目录）。

## 7. 部署

- `deploy/S50phone`：禁用 Weston 的启动脚本，设置 `XDG_RUNTIME_DIR` 和 eglfs 相关环境变量，然后在守护循环里运行 Launcher，崩溃后 1 秒自动重启。
- `deploy/S20phone-restore`：开机时恢复“设置”应用保存的亮度、喇叭通路和音量（读 `data/com.xpang.settings/boot-restore.conf`，没有就什么都不做）。音量要等 PulseAudio 启动后才能设，在后台重试。
- `deploy/phone.conf`：默认配置。
- `deploy/eglfs-kms.json`：关闭硬件光标，并把输出固定为 DSI1 1080×1240。
- **Weston 不能开机自启**：`/etc/init.d/S49weston` 的权限设为 644。busybox 的 `chmod -x` 去不掉组和其他用户的执行位，所以要直接设成 644。
- **不要强制重设显示模式**：不设置 `QT_QPA_EGLFS_ALWAYS_SET_MODE`。
  - 原因：tspi 的 DSI 面板一旦被关闭（CRTC disable）后再打开，就会一直黑屏，只有重启能恢复。开机时 U-Boot 和内核已经点亮了面板，Launcher 必须直接接管，中途不能有任何进程把 CRTC 关掉，Weston 退出时就会这么做。
  - 已验证：Launcher 被 SIGKILL 或 SIGTERM 杀掉，以及执行 `S50phone restart` 时，都不会触发 CRTC 关闭。
- 以后可以把它们整理成 Buildroot overlay。

## 8. 仓库结构

```
launcher/    合成器 + 桌面 + 商店 + 包管理（resources/ 存放主题素材）
sdk/         libphone-sdk、PhoneApp.cmake、共享 QML、.rep
server/      FastAPI 服务
tools/       phonepkg.py
apps/hello/  示例应用（验证整条流程）
apps/settings/ 设置应用（WLAN、声音、亮度；直接访问硬件，见 ADR 0010）
apps/assistant/ 语音助手（对接小智；设备端 MCP 控制外设，见 ADR 0011）
apps/weather/ 天气（和风天气 v1）
deploy/      init 脚本、默认配置
docs/        本文档 + adr/
```

## 9. 第一阶段范围

**包含**：桌面（多页图标网格 + Dock + 状态栏）、商店（浏览 / 安装 / 更新 / 卸载）、生命周期（启动 / 回桌面 / 后台保活 / 多任务 / 崩溃处理）、hello 示例、服务器、打包工具、部署脚本。

**暂不包含**：锁屏、通知中心、设置、配网、签名校验、推送式热更新。（设置和配网已在第一阶段之后由 `apps/settings` 实现。）

## 10. 参考

- 合成器写法可参考 Qt 官方 `qtwayland/examples/wayland`（尤其是 `pure-qml` 和 `multi-output`）、Nemo Mobile / Lipstick 以及 AsteroidOS。
