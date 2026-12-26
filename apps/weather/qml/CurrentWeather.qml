import QtQuick 2.15

// 图标 + 大号温度（212）、天气描述（54）、今天的最高和最低温度（50）
Item {
    Row {
        id: main
        anchors.horizontalCenter: parent.horizontalCenter
        height: 212
        spacing: 36

        Image {
            anchors.verticalCenter: parent.verticalCenter
            width: 140
            height: 140
            sourceSize: Qt.size(width, height)
            source: weather.conditionIcon === "" ? "" : "qrc:/icons/weather/" + weather.conditionIcon + ".svg"
        }
        Item {
            width: temperature.width
            height: parent.height
            Text {
                id: temperature
                // 默认行高约 260 px，超出这一行，所以按数字的实际高度居中
                y: parent.height / 2 - baselineOffset - digits.tightBoundingRect.y - digits.tightBoundingRect.height / 2
                text: weather.temperature + "°"
                font.pixelSize: 180
                font.weight: Font.Light
                renderType: Text.NativeRendering  // 默认的距离场渲染在这个字号下边角发圆
                color: Theme.text
            }
            TextMetrics {
                id: digits
                font: temperature.font
                text: "0"
            }
        }
    }
    Text {
        id: description
        anchors.top: main.bottom
        width: parent.width
        height: 54
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
        text: weather.condition
        font.pixelSize: 40
        color: Theme.text
    }
    Text {
        anchors.top: description.bottom
        width: parent.width
        height: 50
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: "最高 " + weather.high + "°   最低 " + weather.low + "°"
        font.pixelSize: 36
        color: Theme.text
    }
}
