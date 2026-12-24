import QtQuick 2.15
import "."

Rectangle {
    id: root
    signal openPage(string name)
    color: Theme.background

    Flickable {
        id: flick
        anchors.fill: parent
        // 至少留出收起大标题所需的滚动距离
        contentHeight: Math.max(column.y + column.height + 40, height + 140)
        boundsBehavior: Flickable.DragAndOvershootBounds
        pressDelay: 60

        Text {
            id: largeTitle
            x: Theme.margin + 8
            y: 56
            height: 116
            verticalAlignment: Text.AlignVCenter
            text: "设置"
            font.pixelSize: 72
            font.bold: true
            color: Theme.text
            // 下拉回弹时略微放大，和 iOS 一致
            transformOrigin: Item.Left
            scale: 1 + Math.max(0, Math.min(0.12, -flick.contentY / 1200))
        }

        Column {
            id: column
            x: Theme.margin
            y: largeTitle.y + largeTitle.height + 12
            width: parent.width - 2 * Theme.margin
            spacing: 32

            Item {
                width: parent.width
                height: profileCard.height
                Card {
                    id: profileCard
                    SettingRow { height: 176; chevron: true; onClicked: root.openPage("author") }
                }
                // 叠在行上面，不接收输入
                Avatar { id: avatar; x: 28; width: 120; height: 120; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.left: avatar.right
                    anchors.leftMargin: 28
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text { text: "xiaopangxianren"; font.pixelSize: 44; font.bold: true; color: Theme.text }
                    Text { text: "xiaopangxianren@gmail.com"; font.pixelSize: Theme.smallSize; color: Theme.secondary }
                }
            }

            Card {
                SettingRow {
                    icon: "tile-wifi"
                    tileColor: Theme.tileWifi
                    title: "WLAN"
                    value: !wifi.available ? "不可用"
                         : !wifi.enabled ? "关闭"
                         : wifi.connectingSsid !== "" ? "正在连接…"
                         : wifi.current.ssid ? wifi.current.ssid : "未连接"
                    chevron: true
                    onClicked: root.openPage("wifi")
                }
            }

            Card {
                SettingRow {
                    icon: "tile-sound"
                    tileColor: Theme.tileSound
                    title: "声音"
                    value: audio.available ? volumeSlider.shown + "%" : ""
                    last: false
                }
                IosSlider {
                    id: volumeSlider
                    width: parent.width
                    enabled: audio.available
                    leftIcon: "volume-low"
                    rightIcon: "volume-high"
                    value: audio.percent
                    onMoved: audio.percent = value
                    onReleased: audio.save()
                }
                Hint { text: audio.reason }
            }

            Card {
                SettingRow {
                    icon: "tile-display"
                    tileColor: Theme.tileDisplay
                    title: "显示"
                    value: brightness.available ? brightnessSlider.shown + "%" : ""
                    last: false
                }
                IosSlider {
                    id: brightnessSlider
                    width: parent.width
                    enabled: brightness.available
                    from: brightness.minimum
                    leftIcon: "sunny"
                    leftIconScale: 0.7
                    rightIcon: "sunny"
                    value: brightness.percent
                    onMoved: brightness.percent = value
                    onReleased: brightness.save()
                }
                Hint { text: brightness.reason }
            }
        }
    }

    // 收缩后的小标题栏
    Rectangle {
        readonly property real progress: Math.max(0, Math.min(1, (flick.contentY - 60) / 60))
        width: parent.width
        height: Theme.headerHeight
        color: "#f7f7fa"
        opacity: progress
        visible: progress > 0
        Text {
            anchors.centerIn: parent
            text: "设置"
            font.pixelSize: 38
            font.bold: true
            color: Theme.text
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            color: Theme.separator
        }
    }

    // 滑条不可用时的原因
    component Hint: Text {
        width: parent.width
        visible: text.length > 0
        leftPadding: 28
        rightPadding: 28
        bottomPadding: 24
        wrapMode: Text.Wrap
        font.pixelSize: Theme.smallSize
        color: Theme.secondary
    }
}
