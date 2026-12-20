# 09: 桌面完善——状态栏 + 多页 + Dock + Theme

**What to build:** 让桌面看起来像一部类 iOS 的手机：
- 顶部状态栏显示时间、网络状态和电量
- 图标网格可以左右滑动翻页
- 底部 Dock 带毛玻璃效果
- 图标为圆角样式，交互有弹性动画
- 所有颜色、尺寸、曲线统一放在 Theme 单例里

**Blocked by:** 02

**Status:** done

- [x] 板级能力（电池、网络状态、背光）通过接口抽象：host 构建用假数据实现，rk3566 构建读 sysfs 或网卡状态
- [x] 多页网格的行列数由 Theme 根据逻辑分辨率 1080×1240 计算
- [x] Dock 里放哪些应用可以配置，默认放商店
- [x] 全部素材自制或使用开源素材，在 docs 里登记每个素材的来源和许可证
- [x] 在 WSLg 上手动验证滑动翻页、动画效果和状态栏刷新

## Comments

**2026-12-20 实现总结**

决定（已和用户确认）：
- 测试切入点是板级状态接口和 Dock 配置。
- 状态栏只在桌面、商店、多任务上显示，应用全屏时不显示。
- 没有电池时显示插头。
- Dock 里的应用不在网格里重复出现。

- `BoardStatus`（核心库）：属性有 `batteryPresent`、`batteryLevel`、`charging`、`networkType`、`wifiStrength`、`brightness`（可写），变化时发 `changed`。
  - `SysfsBoardStatus(root)`：
    - 电池：第一个 type 为 `Battery` 的 power_supply。
    - 网络：operstate 正好是 `up` 的网卡才算连上（板子上 wlan1 是 `unknown`，被排除）；有 `wireless` 目录的算 WiFi，优先于有线。
    - 信号：取 `/proc/net/wireless` 的 level（dBm），分界是 -55、-70、-85，换算成 0–3 格。
    - 背光：取第一个 backlight 设备，换算成百分比；写入时不低于 5%，只写 brightness，不碰 bl_power。
  - `FakeBoardStatus`：给宿主机用，电量和 WiFi 格数会循环变化。
  - main.cpp 按 `CMAKE_CROSSCOMPILING` 选择实现：板子上每 5 秒轮询一次，宿主机每 2 秒。
- `PhoneConfig::dockApps()`：读 `[desktop] dock`，逗号分隔，会去掉首尾空白、去重，最多 4 个；未配置时只有商店，配置成空值则 Dock 为空。
- `AppRegistry::appIds`：全部应用 id，每次扫描后更新。
- UI：
  - `StatusBar`：时间、网络和电池图标都用 Canvas 画，在商店页上用深色。
  - `Desktop`：
    - 横向 ListView 分页，每页一个 Grid，行列数来自 `Theme.desktopRows` / `iconsPerPage`；带页码点。
    - 注册表重新扫描时，用 `keepPage` 保持所在页。
    - Dock 是 `FrostedGlass`，把壁纸的对应区域缩小 10 倍后做 9 点模糊，叠一层白色，再裁成圆角。
  - `RoundedMask` 给图标做圆角。这两个效果都是自写的 GLSL，因为宿主机没有 QtGraphicalEffects。
  - 回到桌面和页码点切换用 OutBack 曲线做回弹。
- 素材：`docs/ASSETS.md` 登记了每个素材的来源和许可证（自制素材、系统字体）。
- 测试：
  - `tst_boardstatus`（新增）13 个用例：
    - 无电池
    - 电量和充电状态，没变化时不发信号
    - 断网
    - WiFi 信号四档
    - 有线
    - WiFi 优先于有线
    - 无背光
    - 背光读写和最低亮度
  - `tst_phoneconfig` 新增 3 个 Dock 配置的用例。
- 验证：
  - 宿主机截图：两页网格、商店页的深色状态栏。中途修了两个问题：一是 Qt 5 传给 ShaderEffect 的颜色是预乘 alpha 的，导致 Dock 发灰；二是 ListView 没设 highlight 范围，翻页后停靠位置不对。
  - 板子截图：着色器在 Mali 上编译通过，WiFi 满格（-32 dBm），显示插头图标。
  - 用户在 WSLg 上手动验证了翻页、回弹动画、状态栏刷新、编辑态翻页，全部正常。
- 提交前自查后修了 1 处：注册表重新扫描后桌面会跳回第一页。
- 遗留：
  - 背光只有接口，界面上还没有调节入口。
  - 网格按注册表的顺序排列，同前缀的名字会出现“应用10”排在“应用2”前面的情况，不支持拖动排序。
