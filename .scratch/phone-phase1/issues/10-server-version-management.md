# 10: 服务器版本管理

**What to build:** 服务器为每个应用只保留最近 5 个版本，可以按 versionCode 下载指定的历史版本。开发者可以用带 token 的接口或打包工具下架某个版本或整个应用。

**Blocked by:** 03

**Status:** done

- [x] 上传新版本后，自动清理超过保留数量的旧版本，元数据和文件都删掉；保留数量可以配置
- [x] 下载接口支持 `versionCode` 参数；`GET /api/v1/apps/{id}` 返回该应用的版本历史
- [x] 新增接口 `DELETE /api/v1/apps/{id}[/{versionCode}]`，需要 token
- [x] 打包工具新增 `delete` 子命令
- [x] pytest 测试覆盖：保留策略、下载指定版本、下架、下架后列表正确更新

## Comments

**2026-12-20 实现总结**

- 保留策略按 (应用, 架构) 分别计数：每个架构保留 versionCode 最大的 N 个（默认 5，环境变量 `PHONE_SERVER_KEEP_VERSIONS`，`create_app(keep_versions=)`）。清理在 `AppStore.add()` 的同一个 `BEGIN IMMEDIATE` 写事务里进行，元数据和 `<arch>.tpk`/`<arch>.png` 都在写锁内删除，目录空了顺带删掉。文件不能放到提交之后再删：code review 指出，那样的话并发上传同一版本时，可能删掉对方刚写好的包或刚建的目录。改小保留数量不会立刻清理，等该应用该架构下次上传。
- 上传的 versionCode 比保留的 N 个都旧时返回 409（`OutdatedVersion`，`force` 也不行），避免“201 但立刻被清理”。
- 下载接口支持 `versionCode`；列表和详情的 `downloadUrl` 现在带上 `versionCode`，固定指向该项版本（StoreClient 直接用 downloadUrl，无需改动）。
- 详情新增 `versions`：该架构的历史，新的在前，每项 `versionCode`/`version`/`size`/`sha256`/`uploadedAt`（ISO 8601 UTC）/`downloadUrl`。原有字段不变，StoreClient 只解析列表，不受影响。
- `DELETE /api/v1/apps/{id}[/{versionCode}][?arch=]`：需要 token，不传 arch 删所有架构，成功 204，没有可删的 404。`AppStore.delete()` 同样在写锁内删除元数据和文件。
- `tools/phonepkg.py delete <id> [versionCode] [--arch]`；server/token 解析和 HTTP 错误处理从 upload 中抽成 `server_and_token()`/`send()` 共用。
- 测试：`cd server && uv run pytest` 共 38 个，新增 `tests/test_versions.py` 9 个（TestClient）和 phonepkg 端到端 1 个。环境变量 `PHONE_SERVER_KEEP_VERSIONS` 手工验证过（keep=2 时上传 3 个版本只剩 [3, 2]）。
- 没有在板子上验证商店：列表字段只新增、downloadUrl 只多了一个查询参数。
