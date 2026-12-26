import QtQuick 2.15
import QtQuick.Window 2.15
import QtWayland.Compositor 1.15
import "."

WaylandCompositor {
    id: compositor
    socketName: phoneSocketName

    // 打开应用：内置应用（商店）在 Launcher 内打开，其他交给 appLifecycle。main.cpp 的 --launch 也走这里。
    function openApp(appId) { screen.openApp(appId) }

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

                // 正在显示的应用窗口。新窗口画出第一帧后才换过去，之前保持原来的画面，否则会黑屏一下。
                property QtObject appWindow: null
                readonly property bool appShown: appWindow !== null
                readonly property QtObject nextWindow: appLifecycle.foregroundWindow
                readonly property bool nextReady: hasContent(nextWindow)
                onNextWindowChanged: updateAppWindow()
                onNextReadyChanged: updateAppWindow()
                function hasContent(window) {
                    return window !== null && window.surface !== null && window.surface.hasContent
                }
                function updateAppWindow() {
                    // 不用 nextReady：nextWindow 刚变时，它可能还是上一个窗口的值
                    if (nextWindow === null || hasContent(nextWindow))
                        appWindow = nextWindow
                }
                property bool storeOpen: false

                property string pendingUninstall

                function confirmUninstall(appId, name) {
                    pendingUninstall = appId
                    confirmDialog.open("卸载“" + name + "”？", "应用和它的所有数据都会被删除。", "卸载")
                }

                function goHome() {
                    multitask.shown = false
                    storeOpen = false
                    appLifecycle.goHome()
                }

                function openApp(appId) {
                    if (appId === "system.store") {
                        storeOpen = true
                        storeClient.refresh()
                    } else {
                        storeOpen = false
                        appLifecycle.launch(appId)
                    }
                }

                Wallpaper { id: wallpaper; anchors.fill: parent }

                Desktop {
                    anchors.fill: parent
                    backdrop: wallpaper
                    readonly property bool covered: screen.appShown || screen.storeOpen
                    opacity: covered ? 0 : 1
                    scale: covered ? 0.92 : 1
                    enabled: !covered
                    Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }
                    // 回到桌面时图标轻微回弹
                    Behavior on scale { NumberAnimation { duration: Theme.animBounce; easing.type: Easing.OutBack; easing.overshoot: Theme.bounceOvershoot } }
                    onLaunchRequested: screen.openApp(appId)
                    onUninstallRequested: screen.confirmUninstall(appId, name)
                }

                // 内置商店页面，盖在桌面之上；有前台应用时让位给应用
                StorePage {
                    anchors.fill: parent
                    keyboardTop: keyboard.item ? keyboard.item.y : height
                    onUninstallRequested: screen.confirmUninstall(appId, name)
                    readonly property bool shown: screen.storeOpen && !screen.appShown
                    visible: opacity > 0
                    opacity: shown ? 1 : 0
                    scale: shown ? 1 : 0.92
                    enabled: shown
                    Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }
                    Behavior on scale { NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutCubic } }
                    onOpenRequested: screen.openApp(appId)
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
                        shellSurface: screen.appWindow
                        // 前台窗口是 surface 的主视图（多任务卡片只是附加视图）
                        onShellSurfaceChanged: if (shellSurface) { setPrimary(); takeFocus() }
                    }
                }

                MultitaskView {
                    id: multitask
                    anchors.fill: parent
                    onOpenRequested: {
                        shown = false
                        screen.openApp(appId)
                    }
                    onHomeRequested: screen.goHome()
                }

                ConfirmDialog {
                    id: confirmDialog
                    anchors.fill: parent
                    z: 10
                    onAccepted: packageManager.uninstall(screen.pendingUninstall)
                }

                // 状态栏：桌面、商店、多任务上显示；应用全屏时隐藏
                StatusBar {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    z: 15
                    visible: !screen.appShown || multitask.shown
                    color: screen.storeOpen && !multitask.shown ? Theme.statusDark : Theme.statusLight
                }

                Toast {
                    id: toast
                    z: 20
                }

                // 软键盘（商店设置的输入框用）；加载失败时只是没有键盘
                Loader {
                    id: keyboard
                    z: 30
                    width: parent.width
                    source: "KeyboardPanel.qml"
                    onStatusChanged: if (status === Loader.Error) console.warn("virtual keyboard unavailable")
                }

                // 桌面上也显示：上滑停住可以进入多任务
                GestureBar {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    onSwipedUp: screen.goHome()
                    onHeldUp: multitask.shown = true
                }
            }
        }
    }

    function appName(appId) {
        const info = appRegistry.get(appId)
        return info.name || appId
    }

    // 停止应用（更新、卸载前）：先礼貌地请它关窗口。崩溃、启动失败弹 Toast。
    // 崩溃的应用窗口随客户端断开自动销毁，前台应用崩溃时 AppLifecycle 已回到桌面。
    Connections {
        target: appLifecycle
        // 有应用切到前台（点图标、点卡片或应用经 IPC 打开别的应用）：收起商店和多任务
        function onForegroundChanged() {
            if (appLifecycle.foregroundAppId !== "") {
                screen.storeOpen = false
                multitask.shown = false
            }
        }
        function onAppCrashed(appId) { toast.show("“" + compositor.appName(appId) + "”已停止运行") }
        function onLaunchFailed(appId, reason) { toast.show("“" + compositor.appName(appId) + "”启动失败") }
        function onCloseRequested(window) {
            if (window && window.toplevel)
                window.toplevel.sendClose()
        }
    }

    // 应用经 SDK 发来的请求（宿主机没有 IPC 时 systemService 为 null）
    Connections {
        target: systemService
        function onToastRequested(callerId, text) { toast.show(text) }
        function onHomeRequested() { screen.goHome() }
        function onBuiltinOpenRequested(appId) {
            screen.goHome()
            screen.openApp(appId)
        }
    }

    XdgShell {
        onToplevelCreated: {
            toplevel.sendFullscreen(Qt.size(Theme.screenWidth, Theme.screenHeight))
            appLifecycle.windowCreated(xdgSurface.surface.client.processId, xdgSurface)
        }
    }
}
