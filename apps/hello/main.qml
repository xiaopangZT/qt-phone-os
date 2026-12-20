import QtQuick 2.15
import QtQuick.Controls 2.15
import Phone.Sdk 1.0

AppWindow {
    id: win
    property int taps: 0
    property string status: ""

    // 调用结束后把结果显示出来；失败时带上原因
    function report(what, reply) {
        win.status = what + "…"
        reply.finished.connect(function (ok, error) {
            win.status = what + (ok ? "：成功" : "：失败（" + error + "）")
        })
    }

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

        // 系统服务（phoneSystem，工单 08）：每个能力一个按钮，结果显示在下面
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            columns: 2
            spacing: 24
            Button {
                width: 360; height: 100; font.pixelSize: 36
                text: "回到桌面"
                onClicked: win.report("回到桌面", phoneSystem.requestHome())
            }
            Button {
                width: 360; height: 100; font.pixelSize: 36
                text: "打开商店"
                onClicked: win.report("打开商店", phoneSystem.launchApp("system.store"))
            }
            Button {
                width: 360; height: 100; font.pixelSize: 36
                text: "显示 Toast"
                onClicked: win.report("Toast", phoneSystem.showToast("来自 Hello 的问候"))
            }
            Button {
                width: 360; height: 100; font.pixelSize: 36
                text: "系统信息"
                onClicked: win.status = phoneSystem.available
                    ? "系统版本 " + phoneSystem.systemVersion + "\n服务器 " + phoneSystem.serverUrl
                    : "系统服务不可用"
            }
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WrapAnywhere
            text: win.status
            font.pixelSize: 30
            color: "#636366"
        }
    }
}
