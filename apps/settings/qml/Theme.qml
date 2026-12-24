pragma Singleton
import QtQuick 2.15

// 低饱和度配色和尺寸（逻辑分辨率 1080×1240，与物理像素 1:1）
QtObject {
    readonly property color background: "#efeff3"
    readonly property color card: "#ffffff"
    readonly property color pressed: "#e4e5ea"
    readonly property color separator: "#e0e1e6"
    readonly property color text: "#2b2d33"
    readonly property color secondary: "#8b8e97"
    readonly property color accent: "#5f82aa"
    readonly property color danger: "#b9696a"
    readonly property color switchOn: "#8bb394"
    readonly property color switchOff: "#dcdde2"
    readonly property color track: "#dcdde2"
    readonly property color tileWifi: "#7f9dbf"
    readonly property color tileSound: "#c592a0"
    readonly property color tileDisplay: "#a29cc4"

    readonly property int margin: 40
    readonly property int radius: 28
    readonly property int rowHeight: 104
    readonly property int headerHeight: 112
    readonly property int bodySize: 36
    readonly property int smallSize: 28
    readonly property int slideDuration: 320
}
