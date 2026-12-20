import QtQuick 2.15
import "."

// 桌面：多页图标网格（左右滑动翻页）+ 页码点 + 毛玻璃 Dock。
// Dock 里的应用来自 phone.conf 的 [desktop] dock（上下文属性 dockApps），不在网格里重复出现。
Item {
    id: root
    signal launchRequested(string appId)
    signal uninstallRequested(string appId, string name)
    property bool editing: false
    property Item backdrop          // 毛玻璃要模糊的背景（壁纸）
    // 用户所在的页。每次注册表扫描都会重建分页，ListView 会回到第 0 页，用它恢复。
    property int keepPage: 0

    // 已安装的 Dock 应用；其余应用按每页 iconsPerPage 个分页
    readonly property var dockList: dockApps.filter(function (id) { return appRegistry.appIds.indexOf(id) >= 0 })
    readonly property var gridApps: appRegistry.appIds.filter(function (id) { return dockApps.indexOf(id) < 0 })
    readonly property var pages: {
        const result = []
        for (let i = 0; i < gridApps.length; i += Theme.iconsPerPage)
            result.push(gridApps.slice(i, i + Theme.iconsPerPage))
        return result.length > 0 ? result : [[]]
    }

    // 编辑态下点空白处退出
    TapHandler {
        enabled: root.editing
        onTapped: root.editing = false
    }

    component Icon: AppIcon {
        id: icon
        property string appId
        readonly property var info: appRegistry.get(appId)
        iconUrl: info.iconUrl || ""
        label: info.name || appId
        editing: root.editing
        removable: !info.builtin
        onClicked: root.launchRequested(appId)
        onLongPressed: root.editing = true
        onRemoveClicked: root.uninstallRequested(appId, label)
    }

    ListView {
        id: pager
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: Theme.statusBarHeight + Theme.desktopTopMargin
        height: Theme.desktopRows * Theme.iconCellHeight
        orientation: ListView.Horizontal
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: width
        clip: true
        boundsBehavior: Flickable.DragOverBounds   // 首尾页可以拖出一点再弹回
        flickDeceleration: 4000
        highlightMoveDuration: Theme.animNormal
        model: root.pages
        onModelChanged: Qt.callLater(function () {
            pager.currentIndex = Math.max(0, Math.min(root.keepPage, pager.count - 1))
        })
        onMovementEnded: root.keepPage = currentIndex

        delegate: Item {
            width: pager.width
            height: pager.height
            Grid {
                columns: Theme.desktopColumns
                Repeater {
                    model: modelData
                    Icon {
                        width: pager.width / Theme.desktopColumns
                        height: Theme.iconCellHeight
                        appId: modelData
                    }
                }
            }
        }
    }

    // 页码点：当前页更宽、更亮
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: pager.bottom
        height: Theme.pageIndicatorHeight
        spacing: 14
        visible: root.pages.length > 1
        Repeater {
            model: root.pages.length
            Rectangle {
                readonly property bool current: index === pager.currentIndex
                anchors.verticalCenter: parent.verticalCenter
                width: current ? Theme.pageDotSize * 2.4 : Theme.pageDotSize
                height: Theme.pageDotSize
                radius: height / 2
                color: current ? "#ffffffff" : "#80ffffff"
                Behavior on width { NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutBack; easing.overshoot: Theme.bounceOvershoot } }
                TapHandler {
                    onTapped: {
                        root.keepPage = index
                        pager.currentIndex = index
                    }
                }
            }
        }
    }

    // Dock
    FrostedGlass {
        id: dock
        backdrop: root.backdrop
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Theme.dockSideMargin
        anchors.rightMargin: Theme.dockSideMargin
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.gestureBarHeight + Theme.dockBottomMargin
        height: Theme.dockHeight

        Row {
            anchors.centerIn: parent
            Repeater {
                model: root.dockList
                Icon {
                    width: (dock.width - 2 * Theme.dockSideMargin) / Theme.desktopColumns
                    height: Theme.dockHeight
                    appId: modelData
                    showLabel: false
                }
            }
        }
    }

    // 编辑态右上角“完成”（在状态栏下方）
    Rectangle {
        visible: root.editing
        anchors.right: parent.right
        anchors.rightMargin: 40
        anchors.top: parent.top
        anchors.topMargin: Theme.statusBarHeight + 8
        width: 160
        height: 68
        radius: height / 2
        color: "#55ffffff"
        Text {
            anchors.centerIn: parent
            text: "完成"
            font.pixelSize: 32
            font.bold: true
            color: "white"
        }
        TapHandler { onTapped: root.editing = false }
    }

    Text {
        anchors.centerIn: pager
        visible: root.gridApps.length === 0 && root.dockList.length === 0
        text: "apps 目录中暂无应用"
        color: "#ccffffff"
        font.pixelSize: 36
    }
}
