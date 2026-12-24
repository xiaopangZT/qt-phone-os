import QtQuick 2.15
import "."

// 胶囊开关。checked 由外部绑定，点击只发 toggled，由后端决定结果。
Item {
    id: root
    property bool checked: false
    signal toggled(bool value)
    width: 104
    height: 64
    opacity: enabled ? 1 : 0.5

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.switchOn : Theme.switchOff
        Behavior on color { ColorAnimation { duration: 200 } }
    }
    Rectangle {
        width: tap.pressed ? 66 : 56
        height: 56
        radius: 28
        y: 4
        x: root.checked ? parent.width - width - 4 : 4
        color: "white"
        border.color: "#14000000"
        Behavior on x { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        Behavior on width { NumberAnimation { duration: 120 } }
    }
    MouseArea {
        id: tap
        anchors.fill: parent
        anchors.margins: -20
        onClicked: root.toggled(!root.checked)
    }
}
