import QtQuick 2.15
import QtQuick.Controls 2.15
import Phone.Sdk 1.0

// AppWindow：1080×1240 的全屏窗口。内容区自动避开底部系统手势条和弹出的软键盘。
AppWindow {
    Column {
        anchors.fill: parent
        anchors.margins: 64
        anchors.topMargin: 120
        spacing: 32

        Label {
            text: "App Template"
            font.pixelSize: 72
            font.bold: true
            color: "#1c1c1e"
        }

        Label {
            width: parent.width
            wrapMode: Text.WrapAnywhere
            text: "数据目录：" + phoneApp.dataDir
            font.pixelSize: 28
            color: "#8e8e93"
        }

        // 输入框获得焦点时自动弹出软键盘（ADR 0008）
        TextField {
            width: parent.width
            height: 110
            font.pixelSize: 40
            placeholderText: "写点什么，重启应用后还在"
            text: noteStore.text
            onTextEdited: noteStore.text = text
        }

        Label {
            width: parent.width
            wrapMode: Text.Wrap
            visible: noteStore.error.length > 0
            text: noteStore.error
            font.pixelSize: 28
            color: "#ff3b30"
        }
    }
}
