import QtQuick 2.15
import Phone.Sdk 1.0
import "qml"

AppWindow {
    id: window

    // 背景铺满全屏，包括底部手势条后面
    Background {
        width: window.width
        height: window.height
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
                onSwitchCityClicked: cityPanel.shown = true
            }
            SwitchFade {
                id: content
                readonly property bool hasWeather: weather.hasWeather
                anchors.fill: parent
                // 从加载中变成有数据时也淡入
                onHasWeatherChanged: {
                    if (hasWeather && !switching) {
                        opacity = 0
                        fade(1, Theme.fadeIn)
                    }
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
                ForecastCard {
                    y: 660
                    width: parent.width
                    height: 532
                    visible: weather.hasWeather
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

    // 盖住全屏，和舞台用同样的缩放
    CityPanel {
        id: cityPanel
        width: window.width / stage.factor
        height: window.height / stage.factor
        transformOrigin: Item.TopLeft
        scale: stage.factor
        bottomInset: window.bottomInset / stage.factor
        // 键盘弹出时，内容区的底边在键盘上方
        keyboardInset: window.keyboardVisible ? (window.height - parent.height) / stage.factor : 0
        shown: startPage === "city"
    }
}
