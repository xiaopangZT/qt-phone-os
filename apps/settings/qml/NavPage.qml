import QtQuick 2.15
import "."

// 二级页面：导航栏（返回、标题、右侧按钮）+ 内容区
Rectangle {
    id: root
    property string title: ""
    property string backText: "设置"
    default property alias content: body.data
    property alias actions: actionRow.data
    signal back()
    color: Theme.background

    Item {
        id: header
        width: parent.width
        height: Theme.headerHeight
        z: 1

        Item {
            x: 12
            width: backLabel.x + backLabel.width + 16
            height: parent.height
            opacity: backArea.pressed ? 0.4 : 1
            Image {
                id: backIcon
                width: 56; height: 56
                anchors.verticalCenter: parent.verticalCenter
                sourceSize: Qt.size(112, 112)
                source: "qrc:/icons/chevron-back.svg"
            }
            Text {
                id: backLabel
                anchors.left: backIcon.right
                anchors.leftMargin: -6
                anchors.verticalCenter: parent.verticalCenter
                text: root.backText
                font.pixelSize: Theme.bodySize
                color: Theme.accent
            }
            MouseArea { id: backArea; anchors.fill: parent; onClicked: root.back() }
        }
        Text {
            anchors.centerIn: parent
            text: root.title
            font.pixelSize: 38
            font.bold: true
            color: Theme.text
        }
        Row {
            id: actionRow
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Item {
        id: body
        anchors.fill: parent
        anchors.topMargin: Theme.headerHeight
        clip: true
    }
}
