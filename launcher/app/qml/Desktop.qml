import QtQuick 2.15
import "."

Item {
    id: root
    signal launchRequested(string appId)
    signal uninstallRequested(string appId, string name)
    property bool editing: false

    // 编辑态下点空白处退出
    TapHandler {
        enabled: root.editing
        onTapped: root.editing = false
    }

    GridView {
        id: grid
        anchors.fill: parent
        anchors.topMargin: Theme.desktopTopMargin
        anchors.bottomMargin: Theme.gestureBarHeight
        interactive: contentHeight > height
        cellWidth: width / Theme.desktopColumns
        cellHeight: Theme.iconCellHeight
        model: appRegistry
        delegate: AppIcon {
            width: grid.cellWidth
            height: grid.cellHeight
            iconUrl: model.iconUrl
            label: model.name
            editing: root.editing
            removable: !model.builtin
            onClicked: root.launchRequested(model.appId)
            onLongPressed: root.editing = true
            onRemoveClicked: root.uninstallRequested(model.appId, model.name)
        }
    }

    // 编辑态右上角“完成”
    Rectangle {
        visible: root.editing
        anchors.right: parent.right
        anchors.rightMargin: 40
        anchors.top: parent.top
        anchors.topMargin: 30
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
        anchors.centerIn: parent
        visible: appRegistry.count === 0
        text: "apps 目录中暂无应用"
        color: "#ccffffff"
        font.pixelSize: 36
    }
}
