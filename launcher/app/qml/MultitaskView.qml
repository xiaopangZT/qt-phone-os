import QtQuick 2.15
import QtWayland.Compositor 1.15
import "."

// 多任务卡片：运行中的应用按最近使用从左到右排列。
// 卡片显示应用窗口的实时画面（同一个 surface 的第二个视图，不接收输入）。
// 点卡片切回应用，上划卡片关闭应用，点空白处回到桌面。
Item {
    id: root
    property bool shown: false
    signal openRequested(string appId)
    signal homeRequested()

    visible: opacity > 0
    opacity: shown ? 1 : 0
    enabled: shown
    Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }

    readonly property real cardScale: Theme.multitaskCardScale
    readonly property int cardWidth: Math.round(Theme.screenWidth * cardScale)
    readonly property int cardHeight: Math.round(Theme.screenHeight * cardScale)

    // 已上划、等飞出动画结束后再停止的应用。放在根节点而不是卡片里：动画期间
    // runningApps 一变（比如别的应用出了窗口），整个列表重建，卡片和它的状态都会被销毁。
    property var closingApps: []
    // 列表重建后 ListView 会回到第 0 张，用它恢复位置。
    property int keepIndex: 0

    function closeApp(appId, index) {
        closingApps = closingApps.concat([appId])
        keepIndex = index
        closeTimer.restart()
    }

    Timer {
        id: closeTimer
        interval: Theme.animNormal
        onTriggered: {
            const apps = root.closingApps
            root.closingApps = []
            for (let i = 0; i < apps.length; ++i)
                appLifecycle.stop(apps[i])  // 停止后立即从 runningApps 移除
        }
    }

    onShownChanged: {
        if (shown) {
            keepIndex = 0
            list.positionViewAtBeginning()
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.multitaskBackdrop
    }

    // 点卡片以外的地方回到桌面
    MouseArea {
        anchors.fill: parent
        onClicked: root.homeRequested()
    }

    Text {
        anchors.centerIn: parent
        visible: list.count === 0
        text: "没有运行中的应用"
        color: "#b0ffffff"
        font.pixelSize: 36
    }

    ListView {
        id: list
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        height: root.cardHeight + Theme.multitaskHeaderHeight
        orientation: ListView.Horizontal
        spacing: Theme.multitaskCardSpacing
        // 卡片居中停靠
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: (width - root.cardWidth) / 2
        preferredHighlightEnd: (width + root.cardWidth) / 2
        model: appLifecycle.runningApps
        onModelChanged: Qt.callLater(function () {
            if (list.count > 0)
                list.currentIndex = Math.max(0, Math.min(root.keepIndex, list.count - 1))
        })
        onMovementEnded: root.keepIndex = currentIndex

        delegate: Item {
            id: card
            readonly property string appId: modelData
            readonly property var info: appRegistry.get(appId)
            readonly property var window: appLifecycle.runningWindows[appId] || null
            readonly property bool closing: root.closingApps.indexOf(appId) >= 0

            width: root.cardWidth
            height: list.height

            Item {
                id: body
                width: parent.width
                height: parent.height
                y: closing ? -root.height : (swipe.active ? Math.min(0, swipe.translation.y) : 0)
                opacity: closing ? 0 : 1
                Behavior on y { enabled: !swipe.active; NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }

                Row {
                    height: Theme.multitaskHeaderHeight - 16
                    spacing: 16
                    Image {
                        width: 56
                        height: 56
                        anchors.verticalCenter: parent.verticalCenter
                        source: card.info.iconUrl || ""
                        sourceSize: Qt.size(56, 56)
                        visible: status === Image.Ready
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: card.info.name || card.appId
                        color: "white"
                        font.pixelSize: 32
                    }
                }

                Rectangle {
                    id: frame
                    y: Theme.multitaskHeaderHeight
                    width: root.cardWidth
                    height: root.cardHeight
                    color: "black"
                    clip: true

                    WaylandQuickItem {
                        // 只在多任务显示时挂 surface，免得隐藏的卡片成为 surface 的主视图
                        surface: root.shown && card.window ? card.window.surface : null
                        scale: root.cardScale
                        transformOrigin: Item.TopLeft
                        inputEventsEnabled: false
                        enabled: false   // 输入交给卡片的手势处理
                    }

                    // 还没出窗口（启动中）
                    Text {
                        anchors.centerIn: parent
                        visible: !card.window
                        text: "启动中…"
                        color: "#80ffffff"
                        font.pixelSize: 32
                    }
                }
            }

            TapHandler {
                enabled: !card.closing
                onTapped: root.openRequested(card.appId)
            }

            DragHandler {
                id: swipe
                target: null
                enabled: !card.closing
                xAxis.enabled: false
                yAxis.enabled: true
                onActiveChanged: {
                    if (!active && -translation.y > Theme.multitaskCloseThreshold)
                        root.closeApp(card.appId, index)
                }
            }
        }
    }
}
