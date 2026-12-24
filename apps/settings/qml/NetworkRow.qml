import QtQuick 2.15
import "."

// WiFi 网络的一行：名称、[副标题]、锁、信号；右侧是“连接”按钮、ⓘ 或转圈
Item {
    id: root
    property string ssid
    property string subtitle: ""
    property int bars: 0
    property bool secured: false
    property bool inRange: true
    property bool checked: false
    property bool connecting: false
    property bool showConnect: false
    property bool showInfo: false
    property bool interactive: true
    property bool first: true
    property bool last: true
    signal clicked()
    signal infoClicked()

    width: parent ? parent.width : 0
    height: 96
    clip: true

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: root.first ? 0 : -Theme.radius
        anchors.bottomMargin: root.last ? 0 : -Theme.radius
        radius: Theme.radius
        color: Theme.pressed
        opacity: mouse.pressed ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: mouse.pressed ? 0 : 200 } }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.interactive
        onClicked: root.clicked()
    }

    Column {
        id: labels
        x: 28
        anchors.verticalCenter: parent.verticalCenter
        width: icons.x - x - 20
        opacity: root.inRange ? 1 : 0.4
        Text {
            width: parent.width
            text: root.ssid
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Theme.bodySize
            color: root.checked ? Theme.accent : Theme.text
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: root.subtitle
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: 24
            color: Theme.secondary
        }
    }

    Row {
        id: icons
        anchors.right: parent.right
        anchors.rightMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 14

        Spinner {
            anchors.verticalCenter: parent.verticalCenter
            running: root.connecting
        }
        Image {
            visible: root.secured && root.inRange
            anchors.verticalCenter: parent.verticalCenter
            width: 34; height: 34
            sourceSize: Qt.size(68, 68)
            source: "qrc:/icons/lock.svg"
        }
        Image {
            visible: root.inRange
            anchors.verticalCenter: parent.verticalCenter
            width: 48; height: 48
            sourceSize: Qt.size(96, 96)
            source: "qrc:/icons/signal-" + root.bars + ".svg"
        }
        Rectangle {
            visible: root.showConnect
            anchors.verticalCenter: parent.verticalCenter
            width: 116; height: 60; radius: 30
            color: connectArea.pressed ? "#cfd7e2" : "#e6ebf2"
            opacity: root.interactive ? 1 : 0.4
            Text {
                anchors.centerIn: parent
                text: "连接"
                font.pixelSize: 30
                color: Theme.accent
            }
            MouseArea {
                id: connectArea
                anchors.fill: parent
                anchors.margins: -14
                enabled: root.interactive
                onClicked: root.clicked()
            }
        }
        IconButton {
            visible: root.showInfo
            anchors.verticalCenter: parent.verticalCenter
            width: 72
            icon: "info"
            iconSize: 46
            onClicked: root.infoClicked()
        }
    }

    Rectangle {
        visible: !root.last
        x: 28
        width: parent.width - 28
        height: 2
        anchors.bottom: parent.bottom
        color: Theme.separator
    }
}
