import QtQuick 2.15
import Phone.Launcher 1.0
import "."

// 状态栏：左边时间，右边网络和电量。数据来自 boardStatus（真板子读 sysfs，宿主机用假数据）。
// 图标都用 Canvas 自己画，不用图片素材。
Item {
    id: root
    property color color: Theme.statusLight
    height: Theme.statusBarHeight

    property string time: Qt.formatTime(new Date(), "HH:mm")
    Timer {
        interval: 1000
        running: root.visible
        repeat: true
        triggeredOnStart: true
        onTriggered: root.time = Qt.formatTime(new Date(), "HH:mm")
    }

    Text {
        anchors.left: parent.left
        anchors.leftMargin: Theme.statusBarMargin
        anchors.verticalCenter: parent.verticalCenter
        text: root.time
        color: root.color
        font.pixelSize: Theme.statusBarFontSize
        font.bold: true
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.statusBarMargin
        anchors.verticalCenter: parent.verticalCenter
        spacing: 16

        // 网络：WiFi 扇形（亮的格数 = 信号强度），有线是一个网口，断网是灰色扇形加斜线
        Canvas {
            id: net
            width: 40
            height: 30
            anchors.verticalCenter: parent.verticalCenter
            readonly property int type: boardStatus.networkType
            readonly property int bars: boardStatus.wifiStrength
            readonly property color tint: root.color
            onTypeChanged: requestPaint()
            onBarsChanged: requestPaint()
            onTintChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const on = Qt.rgba(tint.r, tint.g, tint.b, 1)
                const off = Qt.rgba(tint.r, tint.g, tint.b, 0.3)
                if (type === BoardStatus.Ethernet) {
                    ctx.fillStyle = on
                    ctx.fillRect(8, 6, 24, 16)
                    ctx.fillRect(14, 22, 12, 6)
                    ctx.clearRect(12, 10, 3, 6)
                    ctx.clearRect(18.5, 10, 3, 6)
                    ctx.clearRect(25, 10, 3, 6)
                    return
                }
                const cx = width / 2, cy = height - 3
                ctx.lineWidth = 4.5
                ctx.lineCap = "round"
                for (let i = 0; i < 3; ++i) {
                    const r = 7 + i * 8.5
                    ctx.strokeStyle = (type === BoardStatus.Wifi && bars > i) ? on : off
                    ctx.beginPath()
                    ctx.arc(cx, cy, r, -Math.PI * 0.75, -Math.PI * 0.25)
                    ctx.stroke()
                }
                ctx.fillStyle = (type === BoardStatus.Wifi) ? on : off
                ctx.beginPath()
                ctx.arc(cx, cy, 2.8, 0, Math.PI * 2)
                ctx.fill()
                if (type === BoardStatus.NoNetwork) {
                    ctx.strokeStyle = on
                    ctx.lineWidth = 3
                    ctx.beginPath()
                    ctx.moveTo(6, 4)
                    ctx.lineTo(width - 6, height - 2)
                    ctx.stroke()
                }
            }
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: boardStatus.batteryPresent
            text: boardStatus.batteryLevel + "%"
            color: root.color
            font.pixelSize: Theme.statusBarFontSize - 4
        }

        // 电池：外框 + 按电量填充 + 正极；充电时绿色并画闪电。没有电池时画插头（外接电源）。
        Canvas {
            id: battery
            width: 56
            height: 30
            anchors.verticalCenter: parent.verticalCenter
            readonly property bool present: boardStatus.batteryPresent
            readonly property int level: boardStatus.batteryLevel
            readonly property bool charging: boardStatus.charging
            readonly property color tint: root.color
            onPresentChanged: requestPaint()
            onLevelChanged: requestPaint()
            onChargingChanged: requestPaint()
            onTintChanged: requestPaint()

            function roundRect(ctx, x, y, w, h, r) {
                ctx.beginPath()
                ctx.moveTo(x + r, y)
                ctx.arcTo(x + w, y, x + w, y + h, r)
                ctx.arcTo(x + w, y + h, x, y + h, r)
                ctx.arcTo(x, y + h, x, y, r)
                ctx.arcTo(x, y, x + w, y, r)
                ctx.closePath()
            }

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const on = Qt.rgba(tint.r, tint.g, tint.b, 1)
                if (!present) {
                    // 插头：两根插脚 + 插头体 + 电线
                    ctx.fillStyle = on
                    ctx.fillRect(18, 2, 4, 8)
                    ctx.fillRect(30, 2, 4, 8)
                    roundRect(ctx, 13, 9, 26, 12, 4)
                    ctx.fill()
                    ctx.fillRect(24, 20, 4, 9)
                    return
                }
                ctx.strokeStyle = Qt.rgba(tint.r, tint.g, tint.b, 0.45)
                ctx.lineWidth = 2.5
                roundRect(ctx, 1.5, 3.5, 46, 23, 7)
                ctx.stroke()
                ctx.fillStyle = Qt.rgba(tint.r, tint.g, tint.b, 0.45)
                ctx.fillRect(50, 11, 4, 8)
                const fill = Math.max(2, 40 * level / 100)
                ctx.fillStyle = charging ? Theme.batteryCharging : (level <= 20 ? Theme.batteryLow : on)
                roundRect(ctx, 4.5, 6.5, fill, 17, 4)
                ctx.fill()
                if (charging) {
                    ctx.fillStyle = on
                    ctx.strokeStyle = Qt.rgba(0, 0, 0, 0.35)
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.moveTo(27, 2); ctx.lineTo(17, 17); ctx.lineTo(24, 17)
                    ctx.lineTo(21, 28); ctx.lineTo(32, 13); ctx.lineTo(25, 13)
                    ctx.closePath()
                    ctx.fill()
                    ctx.stroke()
                }
            }
        }
    }
}
