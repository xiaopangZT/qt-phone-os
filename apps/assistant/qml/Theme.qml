pragma Singleton
import QtQuick 2.15

// 颜色、尺寸和动画时长。尺寸以 1080×1240 为基准，整体缩放在 main.qml 里做。
QtObject {
    property bool dark: false

    readonly property color background: dark ? "#000000" : "#F2F2F7"
    readonly property color backgroundEnd: dark ? "#0A1220" : "#E4ECF8"   // 静态渐变的另一端
    readonly property color card: dark ? "#1C1C1E" : "#FFFFFF"
    readonly property color primary: dark ? "#0A84FF" : "#007AFF"
    readonly property color record: dark ? "#FF453A" : "#FF3B30"
    readonly property color text: dark ? "#FFFFFF" : "#1C1C1E"
    readonly property color secondary: "#8E8E93"
    readonly property color separator: dark ? "#2C2C2E" : "#E5E5EA"
    readonly property color success: dark ? "#30D158" : "#34C759"

    readonly property int margin: 48
    readonly property int radius: 44
    readonly property int titleSize: 52
    readonly property int bodySize: 40
    readonly property int hintSize: 34
    readonly property int smallSize: 28

    readonly property int fast: 120
    readonly property int normal: 220
    readonly property int slow: 350
}
