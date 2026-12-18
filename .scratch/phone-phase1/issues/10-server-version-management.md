# 10: 服务器版本管理

**What to build:** 服务器为每个应用只保留最近 5 个版本，可以按 versionCode 下载指定的历史版本。开发者可以用带 token 的接口或打包工具下架某个版本或整个应用。

**Blocked by:** 03

**Status:** ready-for-agent

- [ ] 上传新版本后，自动清理超过保留数量的旧版本，元数据和文件都删掉；保留数量可以配置
- [ ] 下载接口支持 `versionCode` 参数；`GET /api/v1/apps/{id}` 返回该应用的版本历史
- [ ] 新增接口 `DELETE /api/v1/apps/{id}[/{versionCode}]`，需要 token
- [ ] 打包工具新增 `delete` 子命令
- [ ] pytest 测试覆盖：保留策略、下载指定版本、下架、下架后列表正确更新
