# 应用商店服务器

FastAPI 实现，接口见 `docs/DESIGN.md` §5。元数据存 SQLite，包存 `storage/<id>/<versionCode>/<arch>.tpk`。
包格式的解析和校验与打包工具共用 `tools/tpk.py`。

## 运行

Python 环境用 uv 管理（`pyproject.toml` + `uv.lock`）：

```bash
cd server
uv sync
PHONE_SERVER_TOKEN=<自己定一个> ./run.sh      # 默认监听 0.0.0.0:8000
```

| 环境变量 | 默认值 | 说明 |
|---|---|---|
| `PHONE_SERVER_TOKEN` | 无 | 上传用的 Bearer token；不设置时拒绝所有上传 |
| `PHONE_SERVER_STORAGE` | `server/storage` | 包和图标的存放目录 |
| `PHONE_SERVER_DB` | `server/apps.db` | SQLite 文件 |
| `PHONE_SERVER_KEEP_VERSIONS` | `5` | 每个应用在每个架构上保留的版本数；上传后清理更旧的（改小后要等该应用下次上传才清理） |
| `PHONE_SERVER_HOST` / `PHONE_SERVER_PORT` | `0.0.0.0` / `8000` | 监听地址 |

token 不要写进仓库。

## 上传

```bash
export PHONE_UPLOAD_TOKEN=<同上>                    # 或写进 ~/.config/phone/phonepkg.json
cmake --build --preset rk3566 --target upload        # 编译 + 打包 + 上传全部应用
cmake --build --preset rk3566 --target hello_upload  # 只传一个
```

服务器地址：CMake 缓存变量 `PHONE_SERVER_URL`，留空时 phonepkg 依次看环境变量 `PHONE_SERVER_URL`、
`~/.config/phone/phonepkg.json` 的 `server`、默认 `http://127.0.0.1:8000`。相同 versionCode 重复上传
会得到 409，开发时可以 `-DPHONE_UPLOAD_FORCE=ON` 或手动 `tools/phonepkg.py upload --force`。

`~/.config/phone/phonepkg.json` 示例：

```json
{ "server": "http://127.0.0.1:8000", "token": "<上传 token>" }
```

## 版本与下架

- 每个应用在每个架构上只保留 versionCode 最大的 N 个版本（`PHONE_SERVER_KEEP_VERSIONS`）。上传的
  versionCode 比保留的版本都旧时返回 409（加 `--force` 也一样）。
- 详情 `GET /api/v1/apps/<id>?arch=` 的 `versions` 是该架构的版本历史（新的在前）；
  下载可以加 `&versionCode=N` 取历史版本，列表和详情给出的 `downloadUrl` 已经带上了 versionCode。
- 下架（需要 token，`--arch` 只删一个架构）：

```bash
tools/phonepkg.py delete com.xpang.hello 3     # 下架 versionCode 3
tools/phonepkg.py delete com.xpang.hello       # 下架整个应用
```

## 测试

```bash
cd server && uv run pytest
```
