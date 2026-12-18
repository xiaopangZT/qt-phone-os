import QtQuick 2.15
import QtQuick.Window 2.15
import QtWayland.Compositor 1.15
import "."

WaylandCompositor {
    id: compositor
    socketName: phoneSocketName

    WaylandOutput {
        id: output
        sizeFollowsWindow: true

        window: Window {
            id: win
            title: "Phone"
            color: "black"
            width: Math.round(Theme.screenWidth * phoneWindowScale)
            height: Math.round(Theme.screenHeight * phoneWindowScale)
            visibility: phoneFullScreen ? Window.FullScreen : Window.Windowed
            visible: true

            // 全屏时按实际屏幕等比适配，窗口模式用 --scale。
            readonly property real contentScale: phoneFullScreen
                ? Math.min(width / Theme.screenWidth, height / Theme.screenHeight)
                : phoneWindowScale

            Item {
                id: screen
                width: Theme.screenWidth
                height: Theme.screenHeight
                anchors.centerIn: parent
                scale: win.contentScale

                Wallpaper { anchors.fill: parent }
            }
        }
    }
}
