pragma Singleton
import QtQuick 2.15

// 颜色和尺寸。尺寸以 1080×1240 为基准，整体缩放在 main.qml 里做。
QtObject {
    readonly property color text: "#FFFFFF"
    readonly property color secondary: Qt.rgba(1, 1, 1, 0.7)
    readonly property color card: Qt.rgba(1, 1, 1, 0.18)
    readonly property color cardBorder: Qt.rgba(1, 1, 1, 0.25)
    readonly property color barGroove: Qt.rgba(0, 0, 0, 0.18)

    readonly property color panel: "#22344D"
    readonly property color danger: "#E5484D"

    readonly property int margin: 32
    readonly property int radius: 32
    readonly property int smallSize: 24

    readonly property int backgroundFade: 600
    // 切换城市时，旧内容淡出、新内容淡入
    readonly property int fadeOut: 150
    readonly property int fadeIn: 300
}
