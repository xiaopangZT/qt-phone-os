import QtQuick 2.15
import "."

Item {
    id: root
    property url iconUrl
    property string label
    signal clicked()

    Column {
        anchors.centerIn: parent
        spacing: 16
        scale: tap.pressed ? 0.88 : 1.0
        Behavior on scale { NumberAnimation { duration: Theme.animFast; easing.type: Easing.OutBack } }

        Item {
            width: Theme.iconSize
            height: Theme.iconSize
            anchors.horizontalCenter: parent.horizontalCenter
            Image {
                anchors.fill: parent
                source: root.iconUrl
                visible: status === Image.Ready
                sourceSize: Qt.size(Theme.iconSize, Theme.iconSize)
                smooth: true
            }
            // 无图标时的占位
            Rectangle {
                anchors.fill: parent
                radius: Theme.iconSize * 0.22
                color: "#8e8e93"
                visible: root.iconUrl.toString() === ""
                Text {
                    anchors.centerIn: parent
                    text: root.label.length > 0 ? root.label.charAt(0) : "?"
                    color: "white"
                    font.pixelSize: Theme.iconSize * 0.45
                    font.bold: true
                }
            }
        }
        Text {
            width: Theme.iconSize + 60
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: root.label
            color: Theme.iconLabelColor
            font.pixelSize: Theme.iconLabelSize
            style: Text.Raised
            styleColor: "#40000000"
        }
    }

    TapHandler {
        id: tap
        onTapped: root.clicked()
    }
}
