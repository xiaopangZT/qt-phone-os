import QtQuick 2.15
import "."

// 通用 Toast：show(text) 在屏幕上方显示一条提示，toastMs 后自动消失；新提示直接替换旧的。
Item {
    id: root
    anchors.horizontalCenter: parent.horizontalCenter
    y: Theme.toastTopMargin
    width: Math.min(bubble.implicitWidth, parent.width - 2 * Theme.toastSideMargin)
    height: label.implicitHeight + 2 * Theme.toastPadding

    function show(text) {
        label.text = text
        shown = true
        hideTimer.restart()
    }

    property bool shown: false
    visible: opacity > 0
    opacity: shown ? 1 : 0
    scale: shown ? 1 : 0.9
    Behavior on opacity { NumberAnimation { duration: Theme.animNormal } }
    Behavior on scale { NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutBack } }

    Timer {
        id: hideTimer
        interval: Theme.toastMs
        onTriggered: root.shown = false
    }

    Rectangle {
        id: bubble
        anchors.fill: parent
        implicitWidth: label.implicitWidth + 2 * Theme.toastPadding * 1.5
        radius: height / 2
        color: Theme.toastBackground

        Text {
            id: label
            anchors.centerIn: parent
            width: Math.min(implicitWidth, root.parent.width - 2 * Theme.toastSideMargin - 3 * Theme.toastPadding)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            // 文字可能来自应用：只按纯文本显示，限制行数，免得伪装成系统消息或盖住屏幕
            textFormat: Text.PlainText
            maximumLineCount: 3
            elide: Text.ElideRight
            color: "white"
            font.pixelSize: Theme.toastFontSize
        }
    }
}
