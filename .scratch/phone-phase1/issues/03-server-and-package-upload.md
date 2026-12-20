# 03: 服务器 + 打包上传

**What to build:** 开发者在 hello 工程里执行一次构建 `upload` 目标，就完成编译、打包成 `.tpk`、上传到 FastAPI 服务器三步。上传后，在服务器上能按架构查到这个应用的清单，也能下载这个包。

**Blocked by:** 02

**Status:** done

- [x] 打包工具（Python）能做三件事：
  - 从构建产物生成 `.tpk`（tar.gz，内含 manifest/icon/bin/lib/res）
  - 校验 manifest
  - 上传
- [x] `phone_add_app` 提供 `phone_package` 和 `upload` 两个构建目标；服务器地址和 token 都可以配置
- [x] 服务器把元数据存在 SQLite，把包存在 `storage/<id>/<versionCode>/<arch>.tpk`
- [x] 服务器提供这些接口：
  - `GET /api/v1/apps?arch=`
  - `GET /api/v1/apps/{id}`
  - `GET /api/v1/apps/{id}/icon`
  - `GET /api/v1/apps/{id}/download`
  - `POST /api/v1/apps`（需要 Bearer token）
- [x] 接口返回的信息包含 size 和 sha256，并预留 signature 字段
- [x] 同一个应用同一个架构重复上传相同的 versionCode 时返回 409；带上 `?force=1` 可以覆盖
- [x] pytest 测试覆盖：
  - 服务器 HTTP 接口：上传、列表、详情、下载、鉴权失败、重复上传、强制覆盖
  - 打包工具的端到端流程：打包 → 上传到测试里启动的服务器 → 下载回来比对 SHA256

## Comments

**2026-12-20 实现总结**

- `tools/tpk.py`：包格式的唯一 Python 实现（只用标准库），phonepkg 和服务器共用。manifest 规则对齐 `appmanifest.cpp`；读包时拒绝绝对路径、`..`、指向包外的符号链接以及设备文件等特殊条目，并要求 exec、icon 在包内。打包时只收 manifest/icon/bin/lib/res，mtime、属主、权限（0755/0644）、gzip 头都固定，相同输入产出相同字节。
- `tools/phonepkg.py`：`pack` / `validate` / `upload` 三个子命令。服务器地址依次取 `--server` → `PHONE_SERVER_URL` → `~/.config/phone/phonepkg.json` → `http://127.0.0.1:8000`；token 依次取 `--token` → `PHONE_UPLOAD_TOKEN` → 配置文件。
- `PhoneApp.cmake`：每个应用生成 `<target>_package` 和 `<target>_upload`，另有汇总目标 `phone_package` 和 `upload`。包输出到 `<build>/packages/<id>-<versionCode>-<arch>.tpk`。缓存变量有 `PHONE_SERVER_URL` 和 `PHONE_UPLOAD_FORCE`；token 不进 CMake。
- `server/`：uv 项目（pyproject + uv.lock），代码分为 `phone_server/store.py`（SQLite 和文件存储）和 `phone_server/app.py`（HTTP）。图标在上传时从包里取出，存成 `storage/<id>/<vc>/<arch>.png`。配置走环境变量，见 `server/README.md`；没有配置 token 时拒绝所有上传。
- 接口细节：列表、详情、下载都需要 `arch`；详情返回该架构的最新版本，字段与列表项相同。版本历史和 `versionCode` 参数留给工单 10。
- 测试：`cd server && uv run pytest`，共 28 个。其中 API 21 个（TestClient），phonepkg 端到端 7 个（真实启动 uvicorn 子进程）。
- 手工验证：host 和 rk3566 两个 preset 的 `upload` 目标都能上传到本地服务器，下载回来的 sha256 一致；第二次上传得到 409。aarch64 包在板子的 busybox tar 上能用 `-tzf` 列出、`-xzf` 解压，权限正确。
- 遗留：服务器对板子是否可达（WSL 网络模式、端口转发）留到 04 处理。
