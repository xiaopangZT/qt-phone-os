import QtQuick 2.15

Rectangle {
    id: root
    function show(text) {
        label.text = text
        opacity = 1
        timer.restart()
    }
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 48
    z: 60
    width: label.width + 72
    height: label.height + 40
    radius: 28
    color: "#e6393b42"
    opacity: 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 200 } }
    Text {
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, 860)
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        font.pixelSize: 30
        color: "white"
    }
    Timer { id: timer; interval: 3500; onTriggered: root.opacity = 0 }
}
