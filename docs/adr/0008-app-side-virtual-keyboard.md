# ADR 0008：软键盘在应用进程内（确认 Q27）

**状态**：已采纳（2026-12-20）。

**背景**：
- 工单 02 中，客户端打印了 `qtvirtualkeyboard currently is not supported at client-side, use QT_IM_MODULE=qtvirtualkeyboard at compositor-side`。我们一度把它当成硬性限制，因而考虑改由合成器提供键盘。
- 核对 Qt 5.15 的 qtwayland 源码后确认，这条日志**只是警告**：`QPlatformInputContextFactory` 仍会创建请求的 qtvirtualkeyboard 输入法。
- 参考项目 custom_weather 一直这样用，在板子上也实测可用：hello 的输入框能弹出键盘并输入。
- 之前宿主机上 hello 加载失败，真正原因是缺少 `QtQuick.Layouts` 和 `Qt.labs.folderlistmodel` 这两个 QML 模块，键盘内部依赖它们。

**决策**：维持 Q27。
- 应用以 `QT_IM_MODULE=qtvirtualkeyboard` 运行。这个变量由 Launcher 在启动应用时设置，SDK 也会兜底设置。
- SDK 的 `AppWindow` 内置 InputPanel，键盘停在系统手势条上方。
- 不使用合成器端的 text-input 方案。

**结果**：
- 每个应用都会打印上面那条警告，可以忽略。
- 宿主机需要安装 `qml-module-qtquick-layouts` 和 `qml-module-qt-labs-folderlistmodel`。
- Launcher 自己的输入框（比如工单 11 的商店设置）由 Launcher 进程自带 InputPanel。S50phone 已经给 Launcher 设置了 `QT_IM_MODULE`，宿主机上由 main.cpp 兜底设置。
- 工单 11 补充：Launcher 用 Loader 加载 `KeyboardPanel.qml`，而不是直接写 InputPanel。缺少键盘依赖的 QML 模块时，只是没有键盘，main.qml 不会整个加载失败；宿主机没装那两个模块时就是这样。Loader 只设宽度，不能 `anchors.fill`，否则 InputPanel 会被撑成整屏高。
