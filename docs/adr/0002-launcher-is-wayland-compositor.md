# ADR 0002：Launcher 自己当 Wayland 合成器

**状态**：已采纳

**备选方案**：
1. 沿用 Weston，Launcher 和应用都作为它的客户端（参考项目就是这样做的）。
2. 用 eglfs 让应用独占屏幕。
3. Launcher 用 QtWaylandCompositor 自己实现合成器。

**决策**：选方案 3。系统里不再运行 Weston；Launcher 在板子上通过 eglfs_kms 输出画面。

**理由**：
- 窗口层级、切换动画、状态栏和手势条的叠加、多任务卡片（直接拿窗口纹理来画）都由我们自己控制。
- Lipstick 和 AsteroidOS 用的也是这个架构，有成熟先例。
- 工具链里已经带了 Qt5WaylandCompositor，GPU 驱动 libmali 也是 wayland-gbm 版本，两者都满足。

**代价**：
- Launcher 一旦崩溃，所有应用都会失去显示。为此 init 脚本里的守护循环会在崩溃后重新拉起 Launcher。
- 需要自己处理 xdg-shell 的各种细节。
