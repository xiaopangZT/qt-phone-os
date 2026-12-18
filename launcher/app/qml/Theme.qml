pragma Singleton
import QtQuick 2.15

// 所有颜色、尺寸、动画曲线集中在这里。尺寸均为逻辑像素（1080×1240）。
QtObject {
    readonly property int screenWidth: phoneLogicalWidth
    readonly property int screenHeight: phoneLogicalHeight

    readonly property color wallpaperTop: "#1d2b64"
    readonly property color wallpaperBottom: "#f8cdda"
    readonly property color wallpaperGlow: "#ffffff"

    readonly property int animFast: 150
    readonly property int animNormal: 280
}
