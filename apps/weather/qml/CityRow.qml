import QtQuick 2.15

// 城市面板里的一行。历史城市左滑露出“删除”
Item {
    id: root
    property bool open: false  // 露出“删除”
    readonly property int removeWidth: 176
    signal openRequested()
    signal closeRequested()
    signal clicked()
    signal removeClicked()

    clip: true

    function settle() {
        snap.to = open ? -removeWidth : 0
        snap.restart()
    }
    onOpenChanged: settle()

    Rectangle {
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        width: root.removeWidth
        visible: content.x < 0
        color: removeArea.pressed ? Qt.darker(Theme.danger, 1.2) : Theme.danger
        Text {
            anchors.centerIn: parent
            text: "删除"
            font.pixelSize: 32
            color: Theme.text
        }
        MouseArea {
            id: removeArea
            anchors.fill: parent
            onClicked: root.removeClicked()
        }
    }

    Rectangle {
        id: content
        width: parent.width
        height: parent.height
        color: area.pressed && !area.moved ? Qt.lighter(Theme.panel, 1.2) : Theme.panel
        NumberAnimation on x { id: snap; running: false; duration: 180; easing.type: Easing.OutCubic }

        MouseArea {
            id: area
            property bool moved: false  // 这次是滑动，不算点击。热门城市不能左滑，但滑过也不算点击
            property real startX: 0
            anchors.fill: parent
            drag.target: model.removable ? content : null
            drag.axis: Drag.XAxis
            drag.minimumX: -root.removeWidth
            drag.maximumX: 0
            preventStealing: drag.active  // 已经在左右滑时，列表不再抢走手势
            onPressed: {
                moved = false
                startX = mapToItem(root, mouse.x, 0).x
                snap.stop()
            }
            onPositionChanged: if (Math.abs(mapToItem(root, mouse.x, 0).x - startX) > drag.threshold) moved = true
            onReleased: finish()
            onCanceled: finish()
            onClicked: if (!moved) root.clicked()
            function finish() {
                var shouldOpen = content.x < -root.removeWidth / 2
                if (shouldOpen === root.open)
                    root.settle()
                else if (shouldOpen)
                    root.openRequested()
                else
                    root.closeRequested()
            }
        }

        Column {
            anchors { left: parent.left; leftMargin: Theme.margin; right: icon.left; rightMargin: 24; verticalCenter: parent.verticalCenter }
            Text {
                width: parent.width
                height: 48
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: model.name
                font.pixelSize: 36
                color: Theme.text
            }
            Text {
                width: parent.width
                height: visible ? 34 : 0
                visible: text !== ""
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: model.region
                font.pixelSize: Theme.smallSize
                color: Theme.secondary
            }
        }
        Image {
            id: icon
            anchors { right: temperature.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            width: 56
            height: 56
            sourceSize: Qt.size(width, height)
            source: model.icon === "" ? "" : "qrc:/icons/weather/" + model.icon + ".svg"
        }
        Text {
            id: temperature
            anchors { right: check.left; rightMargin: 24; verticalCenter: parent.verticalCenter }
            width: 110
            horizontalAlignment: Text.AlignRight
            text: model.icon === "" ? model.temperature : model.temperature + "°"
            font.pixelSize: 40
            color: Theme.text
        }
        Image {
            id: check
            anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: parent.verticalCenter }
            width: 44
            height: 44
            sourceSize: Qt.size(width, height)
            visible: model.current
            source: "qrc:/icons/check.svg"
        }
        Rectangle {
            anchors { left: parent.left; leftMargin: Theme.margin; right: parent.right; rightMargin: Theme.margin; bottom: parent.bottom }
            height: 1
            color: Theme.card
        }
    }
}
