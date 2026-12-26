import QtQuick 2.15

// 风向、风力、湿度、日出、日落，5 等分
Rectangle {
    id: root
    radius: Theme.radius
    color: Theme.card
    border { width: 1; color: Theme.cardBorder }

    Row {
        anchors.fill: parent
        Repeater {
            model: [
                { icon: "compass", name: "风向", value: weather.windDirection },
                { icon: "wind", name: "风力", value: weather.windScale },
                { icon: "droplets", name: "湿度", value: weather.humidity },
                // 日出日落在每日预报里，见工单 03
                { icon: "sunrise", name: "日出", value: "--" },
                { icon: "sunset", name: "日落", value: "--" }
            ]
            Item {
                width: root.width / 5
                height: root.height
                Column {
                    anchors.centerIn: parent
                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 48
                        height: 48
                        sourceSize: Qt.size(width, height)
                        source: "qrc:/icons/" + modelData.icon + ".svg"
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        height: 56
                        verticalAlignment: Text.AlignVCenter
                        text: modelData.value
                        font.pixelSize: 34
                        color: Theme.text
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        height: 36
                        verticalAlignment: Text.AlignVCenter
                        text: modelData.name
                        font.pixelSize: 26
                        color: Theme.secondary
                    }
                }
            }
        }
    }
}
