import QtQuick 2.15
import "."

NavPage {
    id: root
    title: "网络信息"
    backText: "WLAN"
    signal forgetRequested(int netId, string ssid)
    readonly property bool online: wifi.details.length > 0

    Flickable {
        anchors.fill: parent
        contentHeight: column.height + 60
        boundsBehavior: Flickable.DragAndOvershootBounds
        pressDelay: 60

        Column {
            id: column
            x: Theme.margin
            y: 16
            width: parent.width - 2 * Theme.margin
            spacing: 32

            Card {
                visible: root.online
                Repeater {
                    model: wifi.details
                    SettingRow {
                        height: 84
                        title: modelData.label
                        value: modelData.value
                        first: index === 0
                        last: index === wifi.details.length - 1
                    }
                }
            }
            Card {
                visible: root.online
                SettingRow {
                    height: 92
                    title: "忘记此网络"
                    titleColor: Theme.danger
                    clickable: true
                    onClicked: root.forgetRequested(wifi.current.netId, wifi.current.ssid)
                }
            }
            Text {
                visible: !root.online
                width: parent.width
                topPadding: 200
                horizontalAlignment: Text.AlignHCenter
                text: "当前没有连接 WLAN"
                font.pixelSize: Theme.bodySize
                color: Theme.secondary
            }
        }
    }
}
