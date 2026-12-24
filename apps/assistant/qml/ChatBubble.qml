import QtQuick 2.15
import "."

// 一条消息：用户靠右（主色底白字），助手靠左（卡片底），外设操作结果居中小字
Item {
    id: root
    property string kind: "user"
    property string text: ""
    readonly property bool isTool: kind === "tool" || kind === "toolError"
    readonly property bool isUser: kind === "user"
    readonly property int maxTextWidth: 720

    height: isTool ? toolRow.height : bubble.height

    // 文字来自服务器，一律按纯文本显示
    Card {
        id: bubble
        visible: !root.isTool
        color: root.isUser ? Theme.primary : Theme.card
        width: label.width + 72
        height: label.height + 52
        x: root.isUser ? root.width - width : 0

        Text {
            id: label
            anchors.centerIn: parent
            width: Math.min(root.maxTextWidth, Math.ceil(implicitWidth))
            text: root.isTool ? "" : root.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            lineHeight: 1.15
            font.pixelSize: Theme.bodySize
            color: root.isUser ? "white" : Theme.text
        }
    }

    Row {
        id: toolRow
        visible: root.isTool
        anchors.horizontalCenter: parent.horizontalCenter
        height: 44
        spacing: 10
        Icon {
            size: 30
            anchors.verticalCenter: parent.verticalCenter
            name: root.kind === "toolError" ? "circle-alert" : "zap"
            color: root.kind === "toolError" ? Theme.record : Theme.primary
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(root.width - 60, implicitWidth)
            text: root.isTool ? root.text : ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Theme.smallSize
            color: Theme.secondary
        }
    }
}
