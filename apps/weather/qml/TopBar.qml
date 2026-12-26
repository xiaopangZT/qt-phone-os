import QtQuick 2.15

// 城市名，下面一行是日期和星期；数据旧了显示更新时间，认证失败时说明原因并可以重试
Item {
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

        InfoText { text: weather.dateText }
        InfoText { text: weather.updatedText }
        // 还没有数据时，由 StatusView 说明原因
        InfoText { text: weather.needsManualRetry && weather.hasWeather ? weather.message : "" }
        InfoText {
            visible: weather.needsManualRetry && weather.hasWeather
            text: "重试"
            color: Theme.text
            font.underline: true
            MouseArea {
                anchors { fill: parent; margins: -25 }  // 文字太小，点击区域放大到 88 px 高
                onClicked: weather.retry()
            }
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
