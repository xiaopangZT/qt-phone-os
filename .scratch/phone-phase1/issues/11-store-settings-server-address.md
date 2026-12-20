# 11: 商店设置——服务器地址

**What to build:** 用户可以在商店的设置页修改服务器地址，并点"测试连接"检查是否连得上。保存后地址写回 phone.conf，Launcher 重启后依然有效。编辑输入框时会弹出软键盘。

**Blocked by:** 04

**Status:** done

- [x] Launcher 进程内放一个 InputPanel，和应用的做法相同（ADR 0008）；键盘弹出时不能遮住输入框
- [x] 保存前校验地址格式；"测试连接"请求服务器的应用列表接口，并显示结果
- [x] 核心库层测试：配置读写的往返一致性，以及服务器地址修改后商店客户端使用新地址

## Comments

**2026-12-20 实现总结**

- `PhoneConfig::normalizeServerUrl()`：读配置和设置页共用的校验。只接受 http/https，必须有主机，不能带用户名密码、query、fragment；`,` `;` `"` `\` 写进 INI 会被 QSettings 误读，也一并拒绝。省略 scheme 时补 `http://`，去掉末尾的 `/`。
- `PhoneConfig::saveServerUrl()`：按行改写 `[store] serverUrl`，注释和顺序原样保留；没有这个键、这个节或这个文件时补上；用 QSaveFile 原子替换，写入的是 `FullyEncoded` 形式。
- `StoreClient`：构造参数改为 `PhoneConfig *`，`serverUrl` 属性有了 NOTIFY。`saveServerUrl(text)` 依次做：校验 → 写文件 → 作废旧请求 → 清空列表 → 发 `serverUrlChanged` → 从新地址刷新。列表里有应用正在安装、更新或卸载时拒绝保存，否则会收不到安装结果（code review 发现）。`testConnection(text)` 用未保存的地址请求列表接口，结果经 `connectionTested(ok, message)` 报告，期间 `testing` 为 true。
- `SystemService::setStoreServerUrl()`：main.cpp 收到 `serverUrlChanged` 时调用它，应用经 `Phone::System` 读到的 serverUrl 随之更新。
- 界面：商店标题栏新增“设置”按钮，点开后从右侧滑入 `StoreSettings.qml`（输入框、测试连接、保存、结果提示）。键盘弹出时内容区底边让到键盘上沿；页面铺了一层 MouseArea，点击不会漏到下面的商店页。
- 软键盘：main.qml 用 Loader 加载 `KeyboardPanel.qml`（InputPanel 停在手势条上方）。缺键盘依赖的 QML 模块时，Launcher 照常运行，只是没有键盘；宿主机没装那两个模块时就是这样。Loader 只设宽度，`anchors.fill` 会把键盘撑成整屏高。main.cpp 在宿主机上兜底设置 `QT_IM_MODULE`。
- 测试：tst_phoneconfig 新增地址校验（数据驱动）、保存往返（注释保留）、编码字符往返，以及缺键、缺节、缺文件的情况；新增 tst_storeclient（6 个，TestHttpServer）：切换后用新地址、非法地址不改变任何东西、安装中拒绝切换、测试连接（成功、非数组、500、非法地址）。tst_systemservice 新增地址变更同步给应用（在板子上跑，12 个全部通过）。
- 板子验证（临时 Timer + 截图）：设置页键盘停在手势条上方，没有遮住输入框；测试连接显示“连接成功，1 个应用”。真实触摸操作（输入、保存、重启后仍然有效）请用户在板子上确认。
