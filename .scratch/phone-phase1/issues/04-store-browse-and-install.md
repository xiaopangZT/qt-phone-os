# 04: 商店浏览 + 安装

**What to build:** 用户打开桌面上的"商店"（Launcher 内置页面，不能卸载），能看到服务器上适配本设备架构的应用。点"安装"后显示下载进度，安装完成后应用图标出现在桌面上，可以直接启动。

**Blocked by:** 02, 03

**Status:** done

- [x] 商店客户端从 phone.conf 读取服务器地址，拉取应用列表和图标
- [x] 包管理器的安装流程：
  1. 下载到 cache 目录
  2. 校验 SHA256
  3. 用 `tar -tzf` 检查包内路径，拒绝绝对路径和含 `..` 的路径
  4. 用 `tar -xzf` 解压到 `apps/.staging/<id>`
  5. 校验 manifest 的 id、arch、minSystemVersion
  6. 用 rename 原子替换到正式目录
  7. 刷新注册表
- [x] 任何一步失败都要清理 staging 目录和下载缓存，不能留下半装好的应用。商店里显示失败原因
- [x] 商店是内置应用，以虚拟条目的形式出现在注册表里，不能卸载
- [x] 核心库层测试（使用临时根目录和测试里起的 HTTP 服务）覆盖：
  - 安装成功
  - SHA256 不匹配
  - arch 不符
  - minSystemVersion 过高
  - 包内有 `..` 路径
  - 下载中断

## Comments

**2026-12-20 实现总结**

决定（已和用户确认）：只在 PackageInstaller 对外接口这一层写测试；板子通过 SSH 反向隧道访问 WSL 上的服务器；04 就实现覆盖安装时的原子替换；商店的内置 id 是 `system.store`。

- `PackageInstaller`（`launcher/core/packageinstaller.*`）：`install(PackageRef)` 是异步的，结束时发 `finished(appId, ok, error)`，`error` 是给用户看的中文原因，安装过程中发 `progress`。流程：
  1. 下载到 `cache/downloads`，30 秒没有数据算超时；
  2. 校验大小和 SHA256；
  3. 读 tar 头检查条目；
  4. 用 `tar -xzf` 解压到 `.staging/<id>`；
  5. 校验 manifest 的 id、arch、minSystemVersion、versionCode、exec，并确认 exec 解析后仍在包内；
  6. 用 rename 替换。已有旧版本时先挪到 `.staging/<id>.old`，替换失败就挪回去；
  7. 刷新注册表。

  任何一步失败都会删除 staging 目录和下载文件，旧版本保持不动。同一个应用不能同时有两次安装，内置 id 拒绝安装。
- `tarindex.*`：自己用 zlib 解压并解析 tar 头，支持 ustar、GNU 长文件名、pax。**原因**：在板子上实测，busybox 的 `tar -tzf` 会去掉开头的 `/` 和 `../`，硬链接也显示成普通文件，按原方案做的检查在板子上不起作用。已修订 ADR 0003。tar 子进程在 `LC_ALL=C` 下运行。
- `StoreClient`：拉取 `GET /api/v1/apps?arch=`，作为商店页面的模型，提供状态（获取/打开/更新/安装中）、进度和失败原因。没有写测试。
- `AppRegistry`：用 `addBuiltin()` 注入内置条目，排在最前，带 `builtin` 角色。`find()` 只查已安装的应用。安装目录里占用内置 id 的应用会被忽略。
- QML：`StorePage.qml`、`icons/store.svg`。商店盖在桌面之上，上滑手势条可以关闭；main.qml 的根对象提供 `openApp()`，`--launch system.store` 可以直接打开商店。
- 联网：`tools/store-tunnel.sh`。`deploy/phone.conf` 和板子上的 serverUrl 都改为 `http://127.0.0.1:8000`。
- 测试 `tst_packageinstaller` 共 21 个用例，用测试内的 QTcpServer 和 TarBuilder（可以构造恶意包）。宿主机（GNU tar）和板子（busybox，交叉编译后在板子上跑）都全部通过。覆盖：安装成功、用系统 tar 打的包、SHA256 不匹配、arch 不符、minSystemVersion 过高、id 不符、`..` 路径、绝对路径、GNU 长文件名里的 `..`、pax 头里的绝对路径、外链符号链接、外链硬链接、包内符号链接、SHA 正确但包损坏、下载中断、404、覆盖安装、更新失败保留旧版本、拒绝内置 id 和重复安装。
- 真机验证：板子经隧道访问服务器，在商店里点"获取"后安装成功，hello 出现在桌面上，商店里的按钮变为"打开"。
