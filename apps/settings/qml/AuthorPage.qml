import QtQuick 2.15
import "."

NavPage {
    title: "作者信息"

    Flickable {
        anchors.fill: parent
        contentHeight: column.height + 60
        boundsBehavior: Flickable.DragAndOvershootBounds

        Column {
            id: column
            x: Theme.margin
            width: parent.width - 2 * Theme.margin
            spacing: 32

            Column {
                width: parent.width
                topPadding: 24
                spacing: 16
                Avatar { anchors.horizontalCenter: parent.horizontalCenter; width: 240; height: 240 }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "xiaopangxianren"
                    font.pixelSize: 52
                    font.bold: true
                    color: Theme.text
                }
            }
            Card {
                SettingRow { title: "名称"; value: "xiaopangxianren"; last: false }
                SettingRow { title: "邮箱"; value: "xiaopangxianren@gmail.com"; first: false }
            }
            Card {
                SettingRow { title: "应用版本"; value: settingsVersion; last: false }
                SettingRow {
                    title: "系统版本"
                    value: phoneSystem.available ? phoneSystem.systemVersion : "未知"
                    first: false
                }
            }
            Text {
                width: parent.width
                leftPadding: 28
                rightPadding: 28
                wrapMode: Text.Wrap
                lineHeight: 1.3
                font.pixelSize: 26
                color: Theme.secondary
                text: "图标来自 Ionicons（MIT 许可证，© Ionic）。信号强度图标和应用图标为本项目自制。"
            }
        }
    }
}
