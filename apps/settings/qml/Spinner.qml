import QtQuick 2.15

// iOS 风格的菊花转圈
Item {
    id: root
    property bool running: true
    width: 44
    height: 44
    visible: running
    property int step: 0
    Timer {
        interval: 80
        repeat: true
        running: root.running && root.visible
        onTriggered: root.step = (root.step + 1) % 8
    }
    Repeater {
        model: 8
        Rectangle {
            width: root.width * 0.1
            height: root.height * 0.28
            radius: width / 2
            x: (root.width - width) / 2
            y: 0
            color: "#6b6e77"
            opacity: 1 - ((root.step - index + 8) % 8) * 0.11
            transform: Rotation { origin.x: root.width * 0.05; origin.y: root.height / 2; angle: index * 45 }
        }
    }
}
