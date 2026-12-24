import QtQuick 2.15
import "."

AlertDialog {
    id: root
    property string key
    property string ssid
    property bool reveal: false

    title: "输入“" + ssid + "”的密码"
    acceptText: "加入"
    acceptEnabled: input.text.length > 0

    // error：上一次连接失败的原因
    function ask(networkKey, networkSsid, error) {
        key = networkKey
        ssid = networkSsid
        text = error
        input.text = ""
        reveal = false
        open()
        input.forceActiveFocus()
        Qt.inputMethod.show()
    }
    function dismiss() {
        input.focus = false
        Qt.inputMethod.hide()
        input.text = ""
        close()
    }
    function submit() {
        const problem = wifi.checkPassword(key, input.text)
        if (problem !== "") {
            text = problem
            return
        }
        wifi.connectNew(key, input.text)
        dismiss()
    }
    onAccepted: submit()
    onRejected: dismiss()

    Rectangle {
        width: parent.width
        height: 88
        radius: 18
        color: "white"
        border.width: 2
        border.color: input.activeFocus ? Theme.accent : Theme.separator

        TextInput {
            id: input
            anchors.left: parent.left
            anchors.right: revealLabel.left
            anchors.leftMargin: 24
            anchors.rightMargin: 12
            height: parent.height
            verticalAlignment: TextInput.AlignVCenter
            font.pixelSize: Theme.bodySize
            color: Theme.text
            clip: true
            maximumLength: 64
            echoMode: root.reveal ? TextInput.Normal : TextInput.Password
            passwordCharacter: "●"
            // 只要英文键盘，不联想、不自动大写
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase | Qt.ImhPreferLatin
            onAccepted: root.submit()
        }
        Text {
            anchors.fill: input
            verticalAlignment: Text.AlignVCenter
            visible: input.text.length === 0
            text: "密码"
            font.pixelSize: Theme.bodySize
            color: "#bfc1c9"
        }
        Text {
            id: revealLabel
            anchors.right: parent.right
            height: parent.height
            verticalAlignment: Text.AlignVCenter
            leftPadding: 12
            rightPadding: 24
            text: root.reveal ? "隐藏" : "显示"
            font.pixelSize: Theme.smallSize
            color: Theme.accent
            MouseArea { anchors.fill: parent; onClicked: root.reveal = !root.reveal }
        }
    }
}
