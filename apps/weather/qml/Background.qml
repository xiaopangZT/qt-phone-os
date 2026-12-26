import QtQuick 2.15
import Weather 1.0

// 随天气和昼夜变化的竖向渐变
Rectangle {
    id: root

    // 每种背景的上、下两个颜色。深浅按卡片上 70% 白色小字的对比度定（约 3:1），不要调浅
    readonly property var palette: {
        switch (weather.background) {
        case WeatherController.Clear: return ["#1C68C2", "#2A639E"]
        case WeatherController.Rain: return ["#24405F", "#3D5E80"]
        case WeatherController.Snow: return ["#53738F", "#48617A"]
        case WeatherController.Haze: return ["#6B675F", "#625F59"]
        case WeatherController.Night: return ["#0B1636", "#2B3F70"]
        case WeatherController.WetNight: return ["#080F24", "#22304D"]
        default: return ["#4F6478", "#50616F"]
        }
    }
    property color topColor: palette[0]
    property color bottomColor: palette[1]
    Behavior on topColor { ColorAnimation { duration: Theme.backgroundFade } }
    Behavior on bottomColor { ColorAnimation { duration: Theme.backgroundFade } }

    gradient: Gradient {
        GradientStop { position: 0; color: root.topColor }
        GradientStop { position: 1; color: root.bottomColor }
    }
}
