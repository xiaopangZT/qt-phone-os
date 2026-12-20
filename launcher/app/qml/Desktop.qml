import QtQuick 2.15
import "."

Item {
    id: root
    signal launchRequested(string appId)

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
            onClicked: root.launchRequested(model.appId)
        }
    }

    Text {
        anchors.centerIn: parent
        visible: appRegistry.count === 0
        text: "apps 目录中暂无应用"
        color: "#ccffffff"
        font.pixelSize: 36
    }
}
