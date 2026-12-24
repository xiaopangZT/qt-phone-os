import QtQuick 2.15

Item {
    id: root
    property string icon
    property int iconSize: 52
    signal clicked()
    width: 88
    height: 88
    Image {
        anchors.centerIn: parent
        width: root.iconSize
        height: root.iconSize
        sourceSize: Qt.size(root.iconSize * 2, root.iconSize * 2)
        source: "qrc:/icons/" + root.icon + ".svg"
        opacity: !root.enabled ? 0.35 : area.pressed ? 0.4 : 1
    }
    MouseArea {
        id: area
        anchors.fill: parent
        onClicked: root.clicked()
    }
}
