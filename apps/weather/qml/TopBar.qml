import QtQuick 2.15

// 城市名，下面一行是日期和星期；数据旧了显示更新时间，不能自动更新时说明原因。右侧是“切换城市”
Item {
    id: root
    signal switchCityClicked()

    Item {
        id: info
        anchors { left: parent.left; right: button.left; rightMargin: 24; top: parent.top; bottom: parent.bottom }
        opacity: weather.switching ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: weather.switching ? Theme.fadeOut : Theme.fadeIn } }

        Image {
            id: pin
            width: 44
            height: 44
            sourceSize: Qt.size(width, height)
            anchors.verticalCenter: city.verticalCenter
            source: "qrc:/icons/map-pin.svg"
        }
        // 中文字体的默认行高会超出 96 px，所以两行都固定高度
        Text {
            id: city
            anchors { left: pin.right; leftMargin: 12; right: parent.right }
            height: 58
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: weather.cityName
            font.pixelSize: 48
            font.weight: Font.Medium
            color: Theme.text
        }
        Row {
            anchors { left: city.left; bottom: parent.bottom }
            height: 38
            spacing: 24
            // 日期、更新时间、原因和“重试”都有时放不下，整行缩小
            transformOrigin: Item.Left
            scale: Math.min(1, city.width / implicitWidth)

            InfoText { text: weather.dateText }
            InfoText { text: weather.updatedText }
            // 还没有数据时，由 StatusView 说明原因
            InfoText { text: weather.notice }
            InfoText {
                visible: weather.notice !== "" && weather.canRetry
                text: "重试"
                color: Theme.text
                font.underline: true
                MouseArea {
                    anchors { fill: parent; margins: -25 }  // 文字太小，点击区域放大到 88 px 高
                    onClicked: weather.retry()
                }
            }
        }
    }

    Rectangle {
        id: button
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: 200
        height: 88
        radius: height / 2
        color: buttonArea.pressed ? Theme.cardBorder : Theme.card
        border { width: 1; color: Theme.cardBorder }
        Text {
            anchors.centerIn: parent
            text: "切换城市"
            font.pixelSize: 30
            color: Theme.text
        }
        MouseArea {
            id: buttonArea
            anchors.fill: parent
            onClicked: root.switchCityClicked()
        }
    }

    component InfoText: Text {
        height: parent.height
        visible: text !== ""
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 28
        color: Theme.secondary
    }
}
