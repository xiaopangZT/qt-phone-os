import QtQuick 2.15
import "."

// 设备还没有绑定：显示激活码
Card {
    width: 840
    height: column.height + 120

    Column {
        id: column
        anchors.centerIn: parent
        width: parent.width - 120
        spacing: 32

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "绑定设备"
            font.pixelSize: 48
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.2
            text: "在手机或电脑上登录 xiaozhi.me，进入控制台添加设备，输入下面的验证码"
            font.pixelSize: 34
            color: Theme.secondary
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: backend.activationCode
            textFormat: Text.PlainText
            font.pixelSize: 112
            font.weight: Font.DemiBold
            font.letterSpacing: 12
            color: Theme.primary
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "绑定后会自动连接"
            font.pixelSize: Theme.smallSize
            color: Theme.secondary
        }
    }
}
