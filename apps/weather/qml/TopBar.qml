import QtQuick 2.15

// 城市名，下面一行是日期和星期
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
    Text {
        anchors { left: city.left; right: parent.right; bottom: parent.bottom }
        height: 38
        verticalAlignment: Text.AlignVCenter
        text: weather.dateText
        font.pixelSize: 28
        color: Theme.secondary
    }
}
