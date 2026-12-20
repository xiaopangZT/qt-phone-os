# 06: 后台保活 + 多任务

**What to build:**
- 应用回到桌面后在后台继续运行。再次点击它的图标，会切回原来的窗口，不会启动第二个实例。
- 后台应用数量超过上限（默认 4 个）时，关掉最久没用的那个。
- 从手势条上滑后停住，进入多任务卡片视图：卡片横向滑动，点卡片切回该应用，上划卡片关闭该应用。

**Blocked by:** 02

**Status:** done

- [x] 生命周期管理维护所有运行中应用的最近使用顺序，后台上限从 phone.conf 读取
- [x] 多任务卡片使用应用窗口的实时纹理（或最后一帧）
- [x] 关闭流程和 05 一致：close → SIGTERM → SIGKILL
- [x] 核心库层测试覆盖：
  - 应用已在运行时不重复启动
  - 超过上限时淘汰最久未用的应用
  - 关闭应用后列表会更新

## Comments

**2026-12-20 实现总结**

决定（已和用户确认）：
- 只在 AppLifecycle 对外接口这一层写测试，QML 卡片不测。
- 运行中应用列表作为 AppLifecycle 的属性暴露，不单独做模型。
- 后台上限不含前台应用。
- 内置商店不出现在多任务里。

- `AppLifecycle`：
  - 维护最近使用顺序。新启动应用、或切到前台时，把它移到最前；进程退出时移除。
  - `enforceBackgroundLimit()` 在每次 `setForeground` 后检查。后台应用指有窗口、不在前台、不在停止中的应用；还没出窗口的应用不计入，免得启动新应用时提前淘汰。超过 `backgroundLimit` 的部分，按最近使用顺序从旧到新调用 `stop()`，流程和 05 一样：close → SIGTERM → SIGKILL。
  - 新增属性：
    - `runningApps`（QStringList）：最近使用的在前。正在停止的应用不列出，这样上划后卡片立即消失；放弃等待 SIGKILL 后会重新列出。
    - `runningWindows`（appId → 窗口）：两个属性共用 `runningAppsChanged` 信号，窗口创建和销毁时也会发出这个信号。
  - `stop()` 改为 `Q_INVOKABLE`，供卡片调用。
  - **注意**：窗口用属性暴露，而不是用 `Q_INVOKABLE` 返回。方法返回的无 parent QObject 会被 QML 接管所有权，GC 时可能删掉 XdgSurface。
- `AppRegistry::get(appId)`：返回一行的全部角色，多任务卡片用它取应用名和图标。
- UI：
  - `GestureBar`：新增 `heldUp`。上滑超过 80 px 后停住 250 ms 触发，抖动不超过 16 px 视为停住；触发后松手不再算作 swipedUp。手势条现在在桌面上也显示。
  - `MultitaskView`：横向 ListView，卡片居中停靠。卡片用 `WaylandQuickItem` 显示同一个 surface，缩放 0.6，`inputEventsEnabled: false` 且 `enabled: false`。点卡片切回应用；上划超过 200 px，卡片飞出后再调用 `stop()`；点空白处回到桌面；还没出窗口的应用显示“启动中…”。卡片目前是直角，因为宿主机没有 QtGraphicalEffects，没做圆角遮罩。
- 测试：`tst_applifecycle` 新增 6 个用例（含下面自查补的 1 个）：
  - 最近使用顺序
  - 关闭后列表立即更新
  - 超过上限时淘汰最久未用的应用
  - 回桌面后原前台应用计入后台
  - 启动中的应用不计入后台
- 提交前自查（/code-review）后修了 4 处：
  - 上划后延时 `stop()` 的计时器原来放在卡片里。飞出动画期间列表一重建，卡片就被销毁，应用不会被关闭。现在放到 MultitaskView 根节点（`closingApps`）。
  - 列表重建后 ListView 会跳回第 0 张，用 `keepIndex` 恢复位置。
  - 卡片的 `WaylandQuickItem` 只在多任务显示时才挂 surface，前台 ShellSurfaceItem 调用 `setPrimary()`，免得卡片成为 surface 的主视图。
  - SIGKILL 后放弃等待的应用记进 `m_unkillable`，不再参与淘汰，否则每次切换前台都会对它重走一遍停止流程。新增测试 `unkillableAppIsNotEvictedAgain`。
- 真机验证：
  - 原型阶段：后台应用（只剩卡片这一个视图）的画面能正常显示。
  - 用户实测四项全部正常：上滑停住进入卡片、点卡片切回且状态保留、快速上滑回桌面后点图标切回（日志里只有一次 launched）、上划卡片关闭（日志里 `asking ... to close`，退出码 0）。
  - LRU 淘汰没有在真机上测，因为板子上只有一个应用，由核心库测试覆盖。
- 遗留：
  - 卡片消失后、应用还没退出的这段时间里点图标会被拒绝（`launch refused, app is busy`），没有任何提示。
  - 卡片圆角。
