import QtQuick 2.15
import "."

// 大圆角卡片。阴影是预先生成的图片，不做实时模糊；深色背景上看不出阴影，不画
Rectangle {
    color: Theme.card
    radius: Theme.radius

    BorderImage {
        z: -1
        visible: !Theme.dark
        anchors.fill: parent
        anchors.margins: -40
        border { left: 84; top: 84; right: 84; bottom: 84 }
        source: "qrc:/images/shadow-card.png"
    }
}
