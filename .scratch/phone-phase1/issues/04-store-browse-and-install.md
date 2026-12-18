# 04: 商店浏览 + 安装

**What to build:** 用户打开桌面上的"商店"（Launcher 内置页面，不能卸载），能看到服务器上适配本设备架构的应用。点"安装"后显示下载进度，安装完成后应用图标出现在桌面上，可以直接启动。

**Blocked by:** 02, 03

**Status:** ready-for-agent

- [ ] 商店客户端从 phone.conf 读取服务器地址，拉取应用列表和图标
- [ ] 包管理器的安装流程：
  1. 下载到 cache 目录
  2. 校验 SHA256
  3. 用 `tar -tzf` 检查包内路径，拒绝绝对路径和含 `..` 的路径
  4. 用 `tar -xzf` 解压到 `apps/.staging/<id>`
  5. 校验 manifest 的 id、arch、minSystemVersion
  6. 用 rename 原子替换到正式目录
  7. 刷新注册表
- [ ] 任何一步失败都要清理 staging 目录和下载缓存，不能留下半装好的应用。商店里显示失败原因
- [ ] 商店是内置应用，以虚拟条目的形式出现在注册表里，不能卸载
- [ ] 核心库层测试（使用临时根目录和测试里起的 HTTP 服务）覆盖：
  - 安装成功
  - SHA256 不匹配
  - arch 不符
  - minSystemVersion 过高
  - 包内有 `..` 路径
  - 下载中断
