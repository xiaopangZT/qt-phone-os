import QtQuick 2.15
import Phone.Sdk 1.0
import Assistant 1.0
import "qml"

AppWindow {
    id: window
    color: Theme.background

    Binding { target: Theme; property: "dark"; value: settings.darkMode }

    // 1080×1240 的舞台，等比缩放到窗口大小
    Item {
        id: stage
        readonly property real factor: Math.min(window.width / 1080, window.height / 1240)
        width: 1080
        height: 1240
        x: (window.width - width * factor) / 2
        transformOrigin: Item.TopLeft
        scale: factor

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.background }
                GradientStop { position: 0.55; color: Theme.background }
                GradientStop { position: 1; color: Theme.backgroundEnd }
            }
        }

        // y 0–90：状态栏
        Item {
            width: parent.width
            height: 90
            Text {
                id: clock
                x: Theme.margin
                anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: 32
                font.weight: Font.DemiBold
                color: Theme.text
                function refresh() { text = Qt.formatTime(new Date(), "hh:mm") }
                Component.onCompleted: refresh()
                Timer { interval: 1000; running: true; repeat: true; onTriggered: clock.refresh() }
            }
            Row {
                anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: parent.verticalCenter }
                spacing: 12
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: backend.serviceText
                    font.pixelSize: Theme.smallSize
                    color: Theme.secondary
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 38
                    name: backend.serviceText === "离线" ? "wifi-off" : "wifi"
                    color: backend.serviceText === "离线" ? Theme.record : Theme.text
                }
            }
        }

        // y 90–190：标题
        Item {
            y: 90
            width: parent.width
            height: 100
            Text {
                x: Theme.margin
                anchors.verticalCenter: parent.verticalCenter
                text: "语音助手"
                font.pixelSize: Theme.titleSize
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Icon {
                anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: parent.verticalCenter }
                size: 52
                name: "settings"
                color: Theme.secondary
                opacity: gearArea.pressed ? 0.4 : 1
            }
            MouseArea {
                id: gearArea
                anchors.right: parent.right
                width: 148; height: parent.height
                onClicked: pages.settingsOpen = true
            }
        }

        // y 190–820：对话区
        ChatView {
            x: Theme.margin
            y: 190
            width: parent.width - 2 * Theme.margin
            height: 630
            visible: !activation.visible
            onExampleTapped: hint.flash("按住按钮，说“" + text + "”")
        }
        ActivationCard {
            id: activation
            anchors.horizontalCenter: parent.horizontalCenter
            y: 190 + (630 - height) / 2
            visible: backend.activationCode !== ""
        }

        // y 830–900：声波，录音时左侧显示时长
        Waveform {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 830
            width: 656
            height: 70
            mode: backend.state
            level: backend.audioLevel
            canceling: mic.canceling
        }
        Row {
            x: Theme.margin
            y: 830
            height: 70
            spacing: 14
            opacity: backend.state === Backend.Recording ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            Rectangle { width: 16; height: 16; radius: 8; color: Theme.record; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                readonly property int seconds: Math.floor(backend.recordingMs / 1000)
                text: Math.floor(seconds / 60) + ":" + ("0" + seconds % 60).slice(-2)
                font.pixelSize: 36
                color: Theme.text
            }
        }

        MicButton {
            id: mic
            anchors.horizontalCenter: parent.horizontalCenter
            y: 970   // 比规格上移 10，底边避开系统手势条（1192 以下）
            mode: backend.state
            onStarted: backend.startRecording()
            onFinished: backend.stopRecording()
            onCanceled: backend.cancelRecording()
        }

        // y 910–950：状态提示
        Text {
            id: hint
            y: 910
            width: parent.width
            height: 40
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            leftPadding: Theme.margin
            rightPadding: Theme.margin
            elide: Text.ElideRight
            textFormat: Text.PlainText
            font.pixelSize: Theme.hintSize
            color: notice === "" && backend.state === Backend.Error ? Theme.record : Theme.secondary

            property string notice: ""
            function flash(text) { notice = text; noticeTimer.restart() }
            Timer { id: noticeTimer; interval: 2500; onTriggered: hint.notice = "" }

            text: {
                if (notice !== "")
                    return notice
                switch (backend.state) {
                case Backend.Recording: return mic.canceling ? "松开取消" : "松开结束，上滑取消"
                case Backend.Recognizing: return "识别中…"
                case Backend.Replying: return "回复中，按住可打断"
                case Backend.Error: return backend.errorText
                default: return backend.activationCode !== "" ? "等待绑定设备" : "按住说话"
                }
            }
        }
        Connections {
            target: backend
            function onNotice(text) { hint.flash(text) }
            function onStateChanged() { if (backend.state === Backend.Recording) hint.notice = "" }
        }

        // 设置页从右侧滑入
        Item {
            id: pages
            property bool settingsOpen: startPage === "settings"
            anchors.fill: parent
            clip: true
            Loader {
                id: loader
                width: parent.width
                height: parent.height
                x: pages.settingsOpen ? 0 : parent.width
                active: pages.settingsOpen || x < parent.width
                source: "qrc:/qml/SettingsPage.qml"
                Behavior on x { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
                Connections {
                    target: loader.item
                    function onBack() {
                        Qt.inputMethod.hide()
                        pages.settingsOpen = false
                    }
                }
            }
        }
    }
}
