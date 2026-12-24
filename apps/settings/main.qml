import QtQuick 2.15
import QtQuick.Controls 2.15
import Phone.Sdk 1.0
import "qml"

AppWindow {
    id: win
    color: Theme.background

    // 高度固定，不随软键盘收缩：键盘弹出时只有对话框需要让位
    StackView {
        id: stack
        width: win.width
        height: win.height - win.bottomInset
        initialItem: homePage

        // 从右向左滑入，下面一页同时左移三分之一；返回时相反
        pushEnter: Transition { NumberAnimation { property: "x"; from: stack.width; to: 0; duration: Theme.slideDuration; easing.type: Easing.OutCubic } }
        pushExit: Transition { NumberAnimation { property: "x"; from: 0; to: -stack.width / 3; duration: Theme.slideDuration; easing.type: Easing.OutCubic } }
        popEnter: Transition { NumberAnimation { property: "x"; from: -stack.width / 3; to: 0; duration: Theme.slideDuration; easing.type: Easing.OutCubic } }
        popExit: Transition { NumberAnimation { property: "x"; from: 0; to: stack.width; duration: Theme.slideDuration; easing.type: Easing.OutCubic } }
    }

    Component {
        id: homePage
        HomePage { onOpenPage: win.openPage(name) }
    }
    Component {
        id: authorPage
        AuthorPage { onBack: stack.pop() }
    }
    Component {
        id: wifiPage
        WifiPage {
            onBack: stack.pop()
            onInfoRequested: win.openPage("info")
            onPasswordRequested: passwordDialog.ask(key, ssid, "")
            onForgetRequested: forgetDialog.ask(netId, ssid)
            onNotice: toast.show(text)
        }
    }
    Component {
        id: infoPage
        WifiInfoPage {
            onBack: stack.pop()
            onForgetRequested: forgetDialog.ask(netId, ssid)
        }
    }

    function openPage(name) {
        if (stack.busy)   // 动画期间的重复点击
            return
        stack.push({ author: authorPage, wifi: wifiPage, info: infoPage }[name])
    }

    PasswordDialog { id: passwordDialog }

    AlertDialog {
        id: forgetDialog
        property int netId: -1
        title: "忘记此网络？"
        acceptText: "忘记"
        destructive: true
        function ask(id, ssid) {
            netId = id
            text = "设备将不再自动加入“" + ssid + "”，再次连接需要重新输入密码。"
            open()
        }
        onAccepted: {
            close()
            wifi.forget(netId)
        }
    }

    Toast { id: toast }

    Connections {
        target: wifi
        function onConnected(ssid) { toast.show("已连接到“" + ssid + "”") }
        function onMessage(text) { toast.show(text) }
        function onConnectFailed(ssid, message, retryKey) {
            if (retryKey !== "" && stack.depth > 1)
                passwordDialog.ask(retryKey, ssid, message)
            else
                toast.show("无法加入“" + ssid + "”：" + message)
        }
    }

    // 调试用，见 main.cpp 的 PHONE_SETTINGS_PAGE
    Component.onCompleted: {
        if (startPage === "author")
            stack.push(authorPage, StackView.Immediate)
        if (["wifi", "info", "password"].indexOf(startPage) >= 0)
            stack.push(wifiPage, StackView.Immediate)
        if (startPage === "info")
            stack.push(infoPage, StackView.Immediate)
        if (startPage === "password")
            passwordTimer.start()
    }
    Timer {
        id: passwordTimer
        interval: 1500
        onTriggered: passwordDialog.ask("", "Test", "")
    }
}
