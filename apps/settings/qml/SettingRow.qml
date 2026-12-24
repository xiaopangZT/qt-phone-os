import QtQuick 2.15
import "."

// 设置行：[彩色图标] 标题 …… 值 [附加控件] [>]
Item {
    id: root
    property string icon: ""       // 图标文件名（不含路径和扩展名），空则不显示
    property color tileColor: Theme.accent
    property string title: ""
    property color titleColor: Theme.text
    property string value: ""
    property bool chevron: false
    property bool clickable: chevron
    property bool first: true      // 决定按下高亮的圆角
    property bool last: true
    default property alias accessory: accessoryRow.data
    signal clicked()

    width: parent ? parent.width : 0
    height: Theme.rowHeight
    clip: true

    Rectangle {
        // 只有组内首行的上角、末行的下角是圆的：把矩形往外伸，多出来的圆角被 clip 掉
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
        enabled: root.clickable
        onClicked: root.clicked()
    }

    Rectangle {
        id: tile
        visible: root.icon !== ""
        x: 28
        width: 60
        height: 60
        anchors.verticalCenter: parent.verticalCenter
        radius: 15
        color: root.tileColor
        Image {
            anchors.centerIn: parent
            width: 40
            height: 40
            sourceSize: Qt.size(80, 80)
            source: root.icon !== "" ? "qrc:/icons/" + root.icon + ".svg" : ""
        }
    }

    Text {
        id: titleText
        anchors.left: parent.left
        anchors.leftMargin: tile.visible ? 112 : 28
        anchors.verticalCenter: parent.verticalCenter
        text: root.title
        textFormat: Text.PlainText
        font.pixelSize: Theme.bodySize
        color: root.titleColor
    }

    Text {
        anchors.left: titleText.right
        anchors.leftMargin: 24
        anchors.right: accessoryRow.left
        anchors.rightMargin: accessoryRow.width > 0 ? 16 : 0
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideRight
        text: root.value
        textFormat: Text.PlainText   // 网络名称等内容来自外部，不能当富文本解析
        font.pixelSize: Theme.bodySize
        color: Theme.secondary
    }

    Row {
        id: accessoryRow
        anchors.right: chevronIcon.left
        anchors.verticalCenter: parent.verticalCenter
    }

    Image {
        id: chevronIcon
        visible: root.chevron
        width: root.chevron ? 36 : 0
        height: 36
        anchors.right: parent.right
        anchors.rightMargin: root.chevron ? 18 : 28
        anchors.verticalCenter: parent.verticalCenter
        sourceSize: Qt.size(72, 72)
        source: "qrc:/icons/chevron-forward.svg"
    }

    Rectangle {
        visible: !root.last
        anchors.left: titleText.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 2
        color: Theme.separator
    }
}
