pragma Singleton
import QtQuick 2.15

// 所有颜色、尺寸、动画曲线集中在这里。尺寸均为逻辑像素（1080×1240）。
QtObject {
    readonly property int screenWidth: phoneLogicalWidth
    readonly property int screenHeight: phoneLogicalHeight

    readonly property color wallpaperTop: "#1d2b64"
    readonly property color wallpaperBottom: "#f8cdda"
    readonly property color wallpaperGlow: "#ffffff"

    // 桌面
    readonly property int desktopTopMargin: 110
    readonly property int desktopColumns: 4
    readonly property int iconSize: 176
    readonly property int iconCellHeight: 290
    readonly property int iconLabelSize: 30
    readonly property color iconLabelColor: "#ffffff"

    // 底部手势条
    readonly property int gestureBarHeight: 48
    readonly property int gestureHandleWidth: 280
    readonly property int gestureHandleHeight: 12
    readonly property int gestureSwipeThreshold: 120

    readonly property int animFast: 150
    readonly property int animNormal: 280
}
