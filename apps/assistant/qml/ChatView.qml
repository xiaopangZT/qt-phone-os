import QtQuick 2.15
import "."

// 对话区：有消息时是列表，没有时是问候语和示例
Item {
    id: root
    signal exampleTapped(string text)

    ListView {
        id: list
        anchors.fill: parent
        anchors.leftMargin: -Theme.margin   // 裁剪范围放宽，卡片阴影才不会被切掉
        anchors.rightMargin: -Theme.margin
        clip: true
        model: backend.messages
        spacing: 28
        // 用页眉页脚留白：positionViewAtEnd 不计 bottomMargin
        header: Item { height: 16 }
        footer: Item { height: 36 }
        boundsBehavior: Flickable.DragAndOvershootBounds

        delegate: ChatBubble {
            x: Theme.margin
            width: ListView.view.width - 2 * Theme.margin
            kind: model.kind
            text: model.text
        }
        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal; easing.type: Easing.OutCubic }
            NumberAnimation { property: "y"; from: ViewTransition.destination.y + 48; duration: Theme.slow; easing.type: Easing.OutCubic }
        }

        property bool follow: true  // 停在底部时，内容变长要跟着滚
        onMovementEnded: follow = atYEnd
        onCountChanged: { follow = true; Qt.callLater(scrollToEnd) }
        onContentHeightChanged: if (follow) Qt.callLater(scrollToEnd)

        function scrollToEnd() {
            if (moving)
                return
            const from = contentY
            scroll.stop()
            positionViewAtEnd()
            const to = contentY
            if (Math.abs(to - from) < 1)
                return
            contentY = from
            scroll.from = from
            scroll.to = to
            scroll.start()
        }
        NumberAnimation { id: scroll; target: list; property: "contentY"; duration: Theme.slow; easing.type: Easing.OutCubic }
    }

    Column {
        anchors.centerIn: parent
        spacing: 28
        visible: opacity > 0
        opacity: backend.messages.count === 0 ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "有什么可以帮你？"
            font.pixelSize: 56
            font.weight: Font.DemiBold
            color: Theme.text
            bottomPadding: 28
        }
        Repeater {
            model: ["把指示灯变成蓝色", "音量调到百分之五十", "屏幕调亮一点"]
            Card {
                anchors.horizontalCenter: parent.horizontalCenter
                width: example.width + 96
                height: 92
                radius: 46
                scale: area.pressed ? 0.96 : 1
                Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                Text {
                    id: example
                    anchors.centerIn: parent
                    text: modelData
                    font.pixelSize: 36
                    color: Theme.primary
                }
                MouseArea { id: area; anchors.fill: parent; onClicked: root.exampleTapped(modelData) }
            }
        }
    }
}
