import QtQuick 2.15
import QtQuick.Controls 2.15
import Phone.Sdk 1.0

AppWindow {
    id: win
    property int taps: 0

    Column {
        anchors.centerIn: parent
        width: parent.width - 160
        spacing: 40

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Hello"
            font.pixelSize: 120
            font.bold: true
            color: "#1c1c1e"
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WrapAnywhere
            text: "appId: " + phoneApp.appId + "\ndata: " + phoneApp.dataDir
            font.pixelSize: 30
            color: "#636366"
        }
        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 480
            height: 120
            font.pixelSize: 44
            text: win.taps === 0 ? "点我" : "点了 " + win.taps + " 次"
            onClicked: win.taps++
        }
        TextField {
            width: parent.width
            height: 110
            font.pixelSize: 40
            placeholderText: "点这里测试软键盘"
        }
    }
}
