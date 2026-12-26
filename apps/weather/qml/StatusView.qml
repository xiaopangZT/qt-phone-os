import QtQuick 2.15
import Weather 1.0

// 还没有天气数据时显示的说明：加载中、缺少凭据、等待对时、请求失败
Item {
    Column {
        anchors.centerIn: parent
        spacing: 32

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: weather.status !== WeatherController.Loading
            width: 96
            height: 96
            sourceSize: Qt.size(width, height)
            source: "qrc:/icons/circle-alert.svg"
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: weather.status === WeatherController.Loading ? "正在加载天气…" : weather.message
            font.pixelSize: 40
            color: Theme.text
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: text !== ""
            text: {
                switch (weather.status) {
                case WeatherController.MissingCredentials: return "把和风密钥放到系统的配置目录后会自动恢复"
                case WeatherController.InvalidCredentials: return "检查密钥文件，重新放置后会自动恢复"
                case WeatherController.WaitingForClock: return "连上网络后会自动对时"
                default: return ""
                }
            }
            font.pixelSize: 28
            color: Theme.secondary
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: weather.canRetry
            width: 240
            height: 88
            radius: height / 2
            color: retryArea.pressed ? Theme.cardBorder : Theme.card
            border { width: 1; color: Theme.cardBorder }
            Text {
                anchors.centerIn: parent
                text: "重试"
                font.pixelSize: 34
                color: Theme.text
            }
            MouseArea {
                id: retryArea
                anchors.fill: parent
                onClicked: weather.retry()
            }
        }
    }
}
