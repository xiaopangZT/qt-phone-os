import QtQuick 2.15
import Phone.Sdk 1.0
import "qml"

AppWindow {
    id: window

    // 背景铺满全屏，包括底部手势条后面
    Rectangle {
        width: window.width
        height: window.height
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.backgroundTop }
            GradientStop { position: 1; color: Theme.backgroundBottom }
        }
    }

    // 1080×1192 的舞台（手势条以上），等比缩放
    Item {
        id: stage
        readonly property real factor: Math.min(window.width / width, (window.height - window.bottomInset) / height)
        width: 1080
        height: 1192
        x: (window.width - width * factor) / 2
        transformOrigin: Item.TopLeft
        scale: factor

        Item {
            x: Theme.margin
            width: parent.width - 2 * Theme.margin
            height: parent.height

            TopBar {
                y: 32
                width: parent.width
                height: 96
            }
            CurrentWeather {
                y: 128
                width: parent.width
                height: 316
                visible: weather.hasWeather
            }
            DetailCard {
                y: 444
                width: parent.width
                height: 192
                visible: weather.hasWeather
            }
            // 来源标注：和风要求和数据显示在同一页，链接按原样显示
            Text {
                y: 660
                width: parent.width
                height: 92
                visible: weather.hasWeather
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: ["和风天气"].concat(weather.attributions).join("  ")
                font.pixelSize: Theme.smallSize
                color: Theme.secondary
            }

            StatusView {
                y: 128
                width: parent.width
                height: parent.height - y
                visible: !weather.hasWeather
            }
        }
    }
}
