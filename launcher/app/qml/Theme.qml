pragma Singleton
import QtQuick 2.15

// 所有颜色、尺寸、动画曲线集中在这里。尺寸均为逻辑像素（1080×1240）。
QtObject {
    readonly property int screenWidth: phoneLogicalWidth
    readonly property int screenHeight: phoneLogicalHeight

    readonly property color wallpaperTop: "#1d2b64"
    readonly property color wallpaperBottom: "#f8cdda"
    readonly property color wallpaperGlow: "#ffffff"

    // 状态栏
    readonly property int statusBarHeight: 56
    readonly property int statusBarMargin: 48
    readonly property int statusBarFontSize: 30
    readonly property color statusLight: "#ffffff"    // 深色背景上（桌面、多任务）
    readonly property color statusDark: "#1c1c1e"     // 浅色背景上（商店）
    readonly property color batteryLow: "#ff3b30"
    readonly property color batteryCharging: "#34c759"

    // 桌面：多页图标网格，行列数按逻辑分辨率算
    readonly property int desktopTopMargin: 24
    readonly property int desktopColumns: 4
    readonly property int iconSize: 176
    readonly property real iconRadiusRatio: 0.225    // 圆角 = 边长 × 比例
    readonly property int iconCellHeight: 270
    readonly property int pageIndicatorHeight: 48
    readonly property int pageDotSize: 14
    readonly property int desktopRows: Math.max(1, Math.floor(
        (screenHeight - statusBarHeight - desktopTopMargin - pageIndicatorHeight
         - dockHeight - dockBottomMargin - gestureBarHeight) / iconCellHeight))
    readonly property int iconsPerPage: desktopColumns * desktopRows

    // Dock（毛玻璃）
    readonly property int dockHeight: 216
    readonly property int dockSideMargin: 24
    readonly property int dockBottomMargin: 16
    readonly property int dockRadius: 64
    readonly property color dockTint: "#66ffffff"     // 叠在模糊壁纸上的白色，alpha 即混合比例
    readonly property int glassDownsample: 10          // 毛玻璃先缩小这么多倍再模糊
    readonly property int iconLabelSize: 30
    readonly property color iconLabelColor: "#ffffff"

    // 底部手势条
    readonly property int gestureBarHeight: 48
    readonly property int gestureHandleWidth: 280
    readonly property int gestureHandleHeight: 12
    readonly property int gestureSwipeThreshold: 120
    readonly property int gestureHoldThreshold: 80    // 上滑多远后停住才进入多任务
    readonly property int gestureHoldMs: 250
    readonly property int gestureHoldSlop: 16         // 停住时允许的抖动

    // 多任务
    readonly property real multitaskCardScale: 0.6
    readonly property int multitaskCardSpacing: 40
    readonly property int multitaskHeaderHeight: 80
    readonly property int multitaskCloseThreshold: 200
    readonly property color multitaskBackdrop: "#e6101014"

    // 商店
    readonly property color storeBackground: "#f2f2f7"
    readonly property color storeText: "#1c1c1e"
    readonly property color storeSecondaryText: "#8e8e93"
    readonly property color storeAccent: "#007aff"
    readonly property color storeButton: "#e5e5ea"
    readonly property color storeError: "#ff3b30"
    readonly property color storeSuccess: "#34c759"
    readonly property color storeSeparator: "#d1d1d6"
    readonly property int storeMargin: 48
    readonly property int storeIconSize: 140
    readonly property int storeRowHeight: 200

    // Toast
    readonly property int toastTopMargin: 96
    readonly property int toastSideMargin: 48
    readonly property int toastPadding: 28
    readonly property int toastFontSize: 32
    readonly property int toastMs: 2500
    readonly property color toastBackground: "#e61c1c1e"

    readonly property int animFast: 150
    readonly property int animBounce: 420
    readonly property real bounceOvershoot: 1.6
    readonly property int animNormal: 280
}
