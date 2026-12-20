import QtQuick 2.15
import QtQuick.VirtualKeyboard 2.15
import "."

// Launcher 自己的输入框（商店设置）用的软键盘（ADR 0008）。和 SDK 的 AppWindow 一样停在手势条上方；
// 没弹出时 y 等于屏幕高度。main.qml 用 Loader 加载它：缺键盘依赖的 QML 模块时只是没有键盘，桌面照常。
// 高度由 InputPanel 按宽度自己决定，所以 Loader 只能给宽度，不能 anchors.fill（否则键盘被撑成整屏高）。
InputPanel {
    y: Qt.inputMethod.visible ? Theme.screenHeight - height - Theme.gestureBarHeight : Theme.screenHeight
    Behavior on y { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
}
