import QtQuick 2.15
import "."

// 商店设置子页：修改服务器地址、测试连接、保存（写回 phone.conf 并立即生效）。
// keyboardTop：软键盘上沿（没有键盘时等于页面高度），内容区不会延伸到它下面。
Rectangle {
    id: root
    color: Theme.storeBackground
    property real keyboardTop: height
    signal backRequested()

    property string message
    property bool messageIsError: false

    // 每次打开时从当前地址开始编辑
    function reset() {
        input.text = storeClient.serverUrl
        message = ""
        messageIsError = false
    }

    function close() {
        input.focus = false
        Qt.inputMethod.hide()
        root.backRequested()
    }

    function save() {
        const error = storeClient.saveServerUrl(input.text)
        if (error) {
            message = error
            messageIsError = true
        } else {
            close()
        }
    }

    // 吃掉落在空白处的点击，免得漏到下面商店页的刷新、设置按钮上；放在最前面，层级在其他子项之下
    MouseArea { anchors.fill: parent }

    Connections {
        target: storeClient
        function onConnectionTested(ok, text) {
            root.message = text
            root.messageIsError = !ok
        }
    }

    // 标题栏：返回
    Item {
        id: header
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 60
        height: 140

        Text {
            id: back
            anchors.left: parent.left
            anchors.leftMargin: Theme.storeMargin - 12
            anchors.verticalCenter: parent.verticalCenter
            padding: 12
            text: "‹ 商店"
            font.pixelSize: 36
            color: Theme.storeAccent
            opacity: backTap.pressed ? 0.5 : 1
            TapHandler { id: backTap; onTapped: root.close() }
        }
        Text {
            anchors.centerIn: parent
            text: "商店设置"
            font.pixelSize: 40
            font.bold: true
            color: Theme.storeText
        }
    }

    Flickable {
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Math.max(Theme.gestureBarHeight, root.height - root.keyboardTop)
        contentHeight: column.height + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            x: Theme.storeMargin
            y: 20
            width: parent.width - 2 * Theme.storeMargin
            spacing: 24

            Text {
                text: "服务器地址"
                font.pixelSize: 28
                color: Theme.storeSecondaryText
            }

            Rectangle {
                width: parent.width
                height: 96
                radius: 20
                color: "white"
                border.width: input.activeFocus ? 3 : 0
                border.color: Theme.storeAccent

                TextInput {
                    id: input
                    anchors.fill: parent
                    anchors.leftMargin: 28
                    anchors.rightMargin: 28
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 36
                    color: Theme.storeText
                    clip: true
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    onAccepted: root.save()
                    onTextEdited: root.message = ""
                }
                Text {
                    anchors.fill: input
                    verticalAlignment: Text.AlignVCenter
                    visible: input.text.length === 0
                    text: "例如 192.168.31.10:8000"
                    font.pixelSize: 36
                    color: "#c7c7cc"
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "可以省略 http://。保存后写入 phone.conf，立即生效。"
                font.pixelSize: 26
                color: Theme.storeSecondaryText
            }

            Row {
                spacing: 24
                SettingsButton {
                    text: storeClient.testing ? "测试中…" : "测试连接"
                    enabled: !storeClient.testing && input.text.trim().length > 0
                    onClicked: {
                        root.message = ""
                        storeClient.testConnection(input.text)
                    }
                }
                SettingsButton {
                    text: "保存"
                    primary: true
                    enabled: input.text.trim().length > 0
                    onClicked: root.save()
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                visible: text.length > 0
                text: root.message
                font.pixelSize: 30
                color: root.messageIsError ? Theme.storeError : Theme.storeSuccess
            }
        }
    }

    component SettingsButton: Rectangle {
        property alias text: label.text
        property bool primary: false
        signal clicked()
        width: 240
        height: 80
        radius: height / 2
        color: primary ? Theme.storeAccent : Theme.storeButton
        opacity: !enabled ? 0.4 : (tap.pressed ? 0.7 : 1)
        Text {
            id: label
            anchors.centerIn: parent
            font.pixelSize: 32
            font.bold: true
            color: parent.primary ? "white" : Theme.storeAccent
        }
        TapHandler { id: tap; onTapped: parent.clicked() }
    }
}
