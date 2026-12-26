import QtQuick 2.15

// 未来 5 天：标题行 92，5 行各 88
Rectangle {
    id: root
    readonly property int padding: 32
    readonly property int gap: 8  // 列间距

    radius: Theme.radius
    color: Theme.card
    border { width: 1; color: Theme.cardBorder }

    // 温度对应的颜色：-10° 及以下是蓝色，35° 及以上是橙红色，中间渐变
    function temperatureColor(value) {
        var stops = [[-10, "#4A90E2"], [5, "#5AC8E8"], [15, "#7ED59A"], [25, "#FFD54A"], [35, "#FF8A3D"]]
        if (value <= stops[0][0])
            return stops[0][1]
        for (var i = 1; i < stops.length; ++i) {
            if (value <= stops[i][0]) {
                var from = Qt.darker(stops[i - 1][1], 1), to = Qt.darker(stops[i][1], 1)  // 字符串转成颜色
                var t = (value - stops[i - 1][0]) / (stops[i][0] - stops[i - 1][0])
                return Qt.rgba(from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t, from.b + (to.b - from.b) * t, 1)
            }
        }
        return stops[stops.length - 1][1]
    }

    Text {
        id: title
        x: root.padding
        height: 92
        verticalAlignment: Text.AlignVCenter
        text: "未来 5 天"
        font.pixelSize: 32
        font.weight: Font.Medium
        color: Theme.text
    }
    // 来源标注：和风要求和数据显示在同一页，链接按原样显示，不能省略
    Text {
        anchors { left: title.right; leftMargin: 24; right: parent.right; rightMargin: root.padding }
        height: title.height
        horizontalAlignment: Text.AlignRight
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: ["和风天气"].concat(weather.attributions).join("  ")
        font.pixelSize: Theme.smallSize
        color: Theme.secondary
    }

    ListView {
        x: root.padding
        y: title.height
        width: parent.width - 2 * root.padding
        height: 5 * 88
        clip: true
        model: weather.forecast
        // 5 行正好放满，没有可滚动的内容，所以要指定方向才能拖动和回弹
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.DragAndOvershootBounds

        delegate: Item {
            width: ListView.view.width
            height: 88

            Rectangle {  // 分隔线
                width: parent.width
                height: 1
                color: Theme.cardBorder
            }
            Row {
                height: parent.height
                spacing: root.gap

                Item {
                    width: 168
                    height: parent.height
                    Text {
                        id: weekday
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.weekday
                        font.pixelSize: 32
                        color: Theme.text
                    }
                    Text {
                        anchors { left: weekday.right; leftMargin: 12; baseline: weekday.baseline }
                        text: modelData.date
                        font.pixelSize: Theme.smallSize
                        color: Theme.secondary
                    }
                }
                WeatherCell { icon: modelData.dayIcon; text: modelData.dayText }
                WeatherCell { icon: modelData.nightIcon; text: modelData.nightText }
                TemperatureCell { text: modelData.low + "°"; color: Theme.secondary }
                Rectangle {
                    id: scale  // 底槽是 5 天的整体温度范围
                    anchors.verticalCenter: parent.verticalCenter
                    width: 184
                    height: 10
                    radius: height / 2
                    color: Theme.barGroove
                    Rectangle {
                        // 温差很小时也至少画一个圆点
                        x: Math.min(modelData.barStart * scale.width, scale.width - width)
                        width: Math.max(height, (modelData.barEnd - modelData.barStart) * scale.width)
                        height: parent.height
                        radius: height / 2
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: root.temperatureColor(modelData.lowValue) }
                            GradientStop { position: 1; color: root.temperatureColor(modelData.highValue) }
                        }
                    }
                }
                TemperatureCell { text: modelData.high + "°"; color: Theme.text }
            }
        }
    }

    component WeatherCell: Item {
        property alias icon: image.name
        property alias text: label.text
        width: 208
        height: parent.height
        Image {
            id: image
            property string name
            anchors.verticalCenter: parent.verticalCenter
            width: 44
            height: 44
            sourceSize: Qt.size(width, height)
            source: "qrc:/icons/weather/" + name + ".svg"
        }
        Text {
            id: label
            anchors { left: image.right; leftMargin: 8; right: parent.right }
            height: parent.height
            verticalAlignment: Text.AlignVCenter
            // 放不下时先缩小，再省略
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 22
            elide: Text.ElideRight
            textFormat: Text.PlainText
            font.pixelSize: 28
            color: Theme.text
        }
    }
    component TemperatureCell: Text {
        width: 72
        height: parent.height
        horizontalAlignment: Text.AlignRight
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 32
    }
}
