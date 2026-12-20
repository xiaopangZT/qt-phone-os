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

                readonly property bool appShown: appLifecycle.foregroundWindow !== null

                Wallpaper { anchors.fill: parent }

                Desktop {
                    anchors.fill: parent
                    opacity: screen.appShown ? 0 : 1
                    scale: screen.appShown ? 0.92 : 1
                    enabled: !screen.appShown
                    Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }
                    Behavior on scale { NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutCubic } }
                    onLaunchRequested: appLifecycle.launch(appId)
                }

                // 前台应用窗口
                Item {
                    id: appLayer
                    anchors.fill: parent
                    clip: true
                    visible: opacity > 0
                    opacity: screen.appShown ? 1 : 0
                    scale: screen.appShown ? 1 : 0.92
                    Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }
                    Behavior on scale { NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutCubic } }

                    Rectangle { anchors.fill: parent; color: "black" }

                    ShellSurfaceItem {
                        id: appSurface
                        x: 0
                        y: 0
                        shellSurface: appLifecycle.foregroundWindow
                        onShellSurfaceChanged: if (shellSurface) takeFocus()
                    }
                }

                GestureBar {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    visible: screen.appShown
                    onSwipedUp: appLifecycle.goHome()
                }
            }
        }
    }

    XdgShell {
        onToplevelCreated: {
            toplevel.sendFullscreen(Qt.size(Theme.screenWidth, Theme.screenHeight))
            appLifecycle.windowCreated(xdgSurface.surface.client.processId, xdgSurface)
        }
    }
}
