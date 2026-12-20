import QtQuick 2.15
import "."

// 模态确认框：open(title, message, confirmText) 后显示，用户点确认发 accepted()。
Item {
    id: root
    signal accepted()
    property string title
    property string message
    property string confirmText: "确定"
    property bool destructive: true
    readonly property bool shown: visible

    visible: false
    opacity: 0

    function open(t, m, c) {
        title = t
        message = m
        confirmText = c || "确定"
        visible = true
        opacity = 1
    }
    function close() { opacity = 0 }

    Behavior on opacity { NumberAnimation { duration: Theme.animFast } }
    onOpacityChanged: if (opacity === 0) visible = false

    // 遮罩：吃掉所有点击，点空白处取消
    Rectangle {
        anchors.fill: parent
        color: "#66000000"
        MouseArea { anchors.fill: parent; onClicked: root.close() }
    }

    Rectangle {
        id: card
        anchors.centerIn: parent
        width: 720
        height: content.height + buttons.height
        radius: 36
        color: "#f2f2f7"
        scale: root.opacity > 0.5 ? 1 : 1.1
        Behavior on scale { NumberAnimation { duration: Theme.animFast; easing.type: Easing.OutCubic } }
        MouseArea { anchors.fill: parent }  // 卡片上的点击不传到遮罩

        Column {
            id: content
            width: parent.width
            topPadding: 48
            bottomPadding: 40
            spacing: 16
            Text {
                width: parent.width - 80
                anchors.horizontalCenter: parent.horizontalCenter
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: root.title
                font.pixelSize: 40
                font.bold: true
                color: Theme.storeText
            }
            Text {
                width: parent.width - 80
                anchors.horizontalCenter: parent.horizontalCenter
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: root.message
                font.pixelSize: 30
                color: Theme.storeSecondaryText
                visible: text.length > 0
            }
        }

        Row {
            id: buttons
            anchors.bottom: parent.bottom
            width: parent.width
            height: 120
            Repeater {
                model: [
                    { label: "取消", confirm: false },
                    { label: root.confirmText, confirm: true }
                ]
                delegate: Rectangle {
                    width: buttons.width / 2
                    height: buttons.height
                    color: tap.pressed ? "#e0e0e5" : "transparent"
                    radius: 36
                    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.storeSeparator }
                    Rectangle {
                        visible: index === 1
                        anchors.left: parent.left
                        width: 1
                        height: parent.height
                        color: Theme.storeSeparator
                    }
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        font.pixelSize: 36
                        font.bold: modelData.confirm
                        color: modelData.confirm && root.destructive ? Theme.storeError : Theme.storeAccent
                    }
                    TapHandler {
                        id: tap
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: {
                            root.close()
                            if (modelData.confirm)
                                root.accepted()
                        }
                    }
                }
            }
        }
    }
}
