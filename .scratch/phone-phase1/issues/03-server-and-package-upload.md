# 03: 服务器 + 打包上传

**What to build:** 开发者在 hello 工程里执行一次构建 `upload` 目标，就完成编译、打包成 `.tpk`、上传到 FastAPI 服务器三步。上传后，在服务器上能按架构查到这个应用的清单，也能下载这个包。

**Blocked by:** 02

**Status:** ready-for-agent

- [ ] 打包工具（Python）能做三件事：
  - 从构建产物生成 `.tpk`（tar.gz，内含 manifest/icon/bin/lib/res）
  - 校验 manifest
  - 上传
- [ ] `phone_add_app` 提供 `phone_package` 和 `upload` 两个构建目标；服务器地址和 token 都可以配置
- [ ] 服务器把元数据存在 SQLite，把包存在 `storage/<id>/<versionCode>/<arch>.tpk`
- [ ] 服务器提供这些接口：
  - `GET /api/v1/apps?arch=`
  - `GET /api/v1/apps/{id}`
  - `GET /api/v1/apps/{id}/icon`
  - `GET /api/v1/apps/{id}/download`
  - `POST /api/v1/apps`（需要 Bearer token）
- [ ] 接口返回的信息包含 size 和 sha256，并预留 signature 字段
- [ ] 同一个应用同一个架构重复上传相同的 versionCode 时返回 409；带上 `?force=1` 可以覆盖
- [ ] pytest 测试覆盖：
  - 服务器 HTTP 接口：上传、列表、详情、下载、鉴权失败、重复上传、强制覆盖
  - 打包工具的端到端流程：打包 → 上传到测试里启动的服务器 → 下载回来比对 SHA256
