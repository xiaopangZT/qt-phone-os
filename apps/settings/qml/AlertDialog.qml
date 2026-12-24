import QtQuick 2.15
import "."

// iOS 风格的居中提示框：标题、说明、可选的内容、两个按钮
Item {
    id: root
    property string title
    property string text
    property string acceptText: "好"
    property string cancelText: "取消"
    property bool destructive: false
    property bool acceptEnabled: true
    default property alias content: extra.data
    signal accepted()
    signal rejected()

    property bool shown: false
    function open() { shown = true }
    function close() { shown = false }

    anchors.fill: parent
    visible: opacity > 0
    opacity: shown ? 1 : 0
    z: 50
    Behavior on opacity { NumberAnimation { duration: 180 } }

    Rectangle {
        anchors.fill: parent
        color: "#66000000"
        MouseArea { anchors.fill: parent }   // 挡住下面的点击
    }

    Rectangle {
        anchors.centerIn: parent
        width: 720
        height: column.height + 98
        radius: 36
        color: "#f8f8fa"
        scale: root.shown ? 1 : 1.08
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

        Column {
            id: column
            width: parent.width
            topPadding: 40
            bottomPadding: 36
            spacing: 16
            Text {
                x: 40
                width: parent.width - 80
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
                text: root.title
                textFormat: Text.PlainText
                font.pixelSize: 38
                font.bold: true
                color: Theme.text
            }
            Text {
                x: 40
                width: parent.width - 80
                visible: root.text.length > 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: root.text
                textFormat: Text.PlainText
                font.pixelSize: Theme.smallSize
                color: Theme.secondary
            }
            Item {
                id: extra
                x: 40
                width: parent.width - 80
                height: childrenRect.height
                visible: children.length > 0
            }
        }

        Rectangle { width: parent.width; height: 2; y: parent.height - 98; color: Theme.separator }
        Rectangle { width: 2; height: 96; x: parent.width / 2; y: parent.height - 96; color: Theme.separator }

        AlertButton {
            anchors.left: parent.left
            text: root.cancelText
            onClicked: { root.close(); root.rejected() }
        }
        AlertButton {
            anchors.right: parent.right
            text: root.acceptText
            bold: true
            enabled: root.acceptEnabled
            textColor: root.destructive ? Theme.danger : Theme.accent
            onClicked: root.accepted()
        }
    }

    component AlertButton: Item {
        property alias text: label.text
        property alias bold: label.font.bold
        property color textColor: Theme.accent
        signal clicked()
        anchors.bottom: parent.bottom
        width: parent.width / 2
        height: 96
        Text {
            id: label
            anchors.centerIn: parent
            font.pixelSize: Theme.bodySize
            color: parent.textColor
            opacity: !parent.enabled ? 0.35 : area.pressed ? 0.4 : 1
        }
        MouseArea { id: area; anchors.fill: parent; onClicked: parent.clicked() }
    }
}
