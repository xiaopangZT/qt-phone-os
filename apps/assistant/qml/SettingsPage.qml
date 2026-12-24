import QtQuick 2.15
import "."

Rectangle {
    id: root
    signal back()
    color: Theme.background

    // 挡住下面页面的触摸
    MouseArea { anchors.fill: parent }

    Item {
        id: header
        y: 24
        width: parent.width
        height: 112
        Row {
            x: 28
            height: parent.height
            opacity: backArea.pressed ? 0.4 : 1
            Icon { name: "chevron-left"; size: 60; color: Theme.primary; anchors.verticalCenter: parent.verticalCenter }
            Text { text: "返回"; font.pixelSize: 38; color: Theme.primary; anchors.verticalCenter: parent.verticalCenter }
        }
        MouseArea { id: backArea; width: 220; height: parent.height; onClicked: root.back() }
        Text {
            anchors.centerIn: parent
            text: "设置"
            font.pixelSize: 42
            font.weight: Font.DemiBold
            color: Theme.text
        }
    }

    Flickable {
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        contentHeight: column.height + 80
        clip: true

        Column {
            id: column
            x: Theme.margin
            y: 16
            width: parent.width - 2 * Theme.margin
            spacing: 40

            Card {
                width: parent.width
                height: 112
                Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: "深色模式"; font.pixelSize: 38; color: Theme.text }
                Rectangle {
                    anchors { right: parent.right; rightMargin: 40; verticalCenter: parent.verticalCenter }
                    width: 104; height: 62; radius: 31
                    color: settings.darkMode ? Theme.success : Theme.separator
                    Behavior on color { ColorAnimation { duration: Theme.normal } }
                    Rectangle {
                        x: settings.darkMode ? 46 : 4
                        y: 4; width: 54; height: 54; radius: 27
                        color: "white"
                        Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: settings.darkMode = !settings.darkMode }
            }

            Card {
                width: parent.width
                height: server.height + 64
                Column {
                    id: server
                    x: 40; y: 32
                    width: parent.width - 80
                    spacing: 20
                    Text { text: "小智服务器"; font.pixelSize: 38; color: Theme.text }
                    Rectangle {
                        width: parent.width
                        height: 88
                        radius: 24
                        color: Theme.background
                        border.width: 2
                        border.color: input.activeFocus ? Theme.primary : "transparent"
                        TextInput {
                            id: input
                            anchors { left: parent.left; right: save.left; leftMargin: 28; rightMargin: 12 }
                            height: parent.height
                            verticalAlignment: TextInput.AlignVCenter
                            clip: true
                            text: settings.otaUrl
                            font.pixelSize: 32
                            color: Theme.text
                            selectByMouse: true
                            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                            onAccepted: apply()
                            function apply() {
                                problem.text = settings.saveOtaUrl(text)
                                if (problem.text !== "")
                                    return
                                text = settings.otaUrl
                                cursorPosition = 0
                                focus = false
                                Qt.inputMethod.hide()
                            }
                            Component.onCompleted: cursorPosition = 0
                        }
                        Text {
                            id: save
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            padding: 28
                            visible: input.text !== settings.otaUrl
                            width: visible ? implicitWidth : 0
                            text: "保存"
                            font.pixelSize: 32
                            color: Theme.primary
                            MouseArea { anchors.fill: parent; onClicked: input.apply() }
                        }
                    }
                    Text { id: problem; visible: text !== ""; font.pixelSize: Theme.smallSize; color: Theme.record }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        lineHeight: 1.2
                        textFormat: Text.PlainText
                        text: "OTA 地址，清空后保存可恢复默认。\n设备 ID：" + (settings.deviceId || "读不到网卡地址") + "　状态：" + backend.serviceText
                        font.pixelSize: Theme.smallSize
                        color: Theme.secondary
                    }
                }
            }

            Card {
                width: parent.width
                height: list.height + 48
                Column {
                    id: list
                    y: 24
                    width: parent.width
                    Item {
                        width: parent.width
                        height: 84
                        Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: "外设"; font.pixelSize: 38; color: Theme.text }
                        Row {
                            anchors { right: parent.right; rightMargin: 40; verticalCenter: parent.verticalCenter }
                            spacing: 12
                            opacity: reloadArea.pressed ? 0.4 : 1
                            Icon { name: "refresh-cw"; size: 34; color: Theme.primary; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: "重新加载配置"; font.pixelSize: 32; color: Theme.primary }
                        }
                        MouseArea {
                            id: reloadArea
                            anchors.right: parent.right
                            width: 340; height: parent.height
                            onClicked: peripherals.reload()
                        }
                    }
                    Text {
                        visible: peripherals.fileError !== ""
                        x: 40
                        width: parent.width - 80
                        bottomPadding: 20
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: "配置文件有误，只启用了板载功能。" + peripherals.fileError
                        font.pixelSize: Theme.smallSize
                        color: Theme.record
                    }
                    Repeater {
                        model: peripherals.items
                        Item {
                            width: list.width
                            height: info.height + 40
                            Rectangle { x: 40; width: parent.width - 80; height: 2; color: Theme.separator }
                            Rectangle {
                                x: 40
                                y: 20 + 18
                                width: 16; height: 16; radius: 8
                                color: modelData.error === "" ? Theme.success : Theme.record
                            }
                            Column {
                                id: info
                                x: 80; y: 20
                                width: parent.width - 120
                                spacing: 6
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                    text: modelData.name
                                    font.pixelSize: 36
                                    color: Theme.text
                                }
                                Text {
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    text: modelData.error !== "" ? modelData.error
                                        : modelData.type + (modelData.location ? " · " + modelData.location : "")
                                    font.pixelSize: Theme.smallSize
                                    color: modelData.error === "" ? Theme.secondary : Theme.record
                                }
                            }
                        }
                    }
                }
            }

            Text {
                x: 40
                width: parent.width - 80
                wrapMode: Text.WrapAnywhere
                lineHeight: 1.2
                textFormat: Text.PlainText
                text: "外设配置文件：" + peripherals.path + "\n版本 " + appVersion
                font.pixelSize: Theme.smallSize
                color: Theme.secondary
            }
        }
    }
}
