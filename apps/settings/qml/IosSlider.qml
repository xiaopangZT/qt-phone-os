import QtQuick 2.15
import "."

// 细滑条，两端带图标。和 iOS 一样按位移拖动：点一下不会跳变；竖向滑动交给外层列表。
// 拖动期间显示 dragValue，松手后跟随 value。
Item {
    id: root
    property int value: 0
    property int from: 0
    property int to: 100
    property string leftIcon
    property string rightIcon
    property real leftIconScale: 1
    signal moved(int value)
    signal released()

    height: 100
    opacity: enabled ? 1 : 0.4

    property int dragValue: 0
    readonly property int shown: area.dragging ? dragValue : value
    readonly property real ratio: Math.max(0, Math.min(1, (shown - from) / (to - from)))

    Image {
        id: left
        x: 28
        width: 44; height: 44
        anchors.verticalCenter: parent.verticalCenter
        sourceSize: Qt.size(88, 88)
        scale: root.leftIconScale
        source: "qrc:/icons/" + root.leftIcon + ".svg"
    }
    Image {
        id: right
        anchors.right: parent.right
        anchors.rightMargin: 28
        width: 44; height: 44
        anchors.verticalCenter: parent.verticalCenter
        sourceSize: Qt.size(88, 88)
        source: "qrc:/icons/" + root.rightIcon + ".svg"
    }
    Item {
        id: track
        anchors.left: left.right
        anchors.right: right.left
        anchors.margins: 24
        height: parent.height

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 8
            radius: 4
            color: Theme.track
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: knob.x + knob.width / 2
            height: 8
            radius: 4
            color: root.enabled ? Theme.accent : Theme.secondary
        }
        Rectangle {
            // 旋钮下方的淡阴影
            anchors.centerIn: knob
            anchors.verticalCenterOffset: 3
            width: knob.width + 4; height: width; radius: width / 2
            color: "#18000000"
        }
        Rectangle {
            id: knob
            x: root.ratio * (track.width - width)
            anchors.verticalCenter: parent.verticalCenter
            width: 52; height: 52; radius: 26
            color: "white"
            border.color: "#1c000000"
        }
        MouseArea {
            id: area
            anchors.fill: parent
            anchors.leftMargin: -16
            anchors.rightMargin: -16
            property bool dragging: false
            property real startX: 0
            property int startValue: 0
            preventStealing: dragging   // 确定是横向拖动后，不再让外层列表抢走
            function finish() {
                if (!dragging)
                    return
                dragging = false
                root.released()
            }
            onPressed: { startX = mouse.x; startValue = root.value }
            onPositionChanged: {
                if (!dragging) {
                    if (Math.abs(mouse.x - startX) < 8)
                        return
                    startX = mouse.x
                    root.dragValue = startValue
                    dragging = true
                }
                const delta = (mouse.x - startX) / (track.width - knob.width) * (root.to - root.from)
                const v = Math.max(root.from, Math.min(root.to, Math.round(startValue + delta)))
                if (v !== root.dragValue) {
                    root.dragValue = v
                    root.moved(v)
                }
            }
            onReleased: finish()
            onCanceled: finish()
        }
    }
}
