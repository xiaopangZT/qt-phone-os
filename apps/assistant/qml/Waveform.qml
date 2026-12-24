import QtQuick 2.15
import Assistant 1.0
import "."

// 声波：录音时从中间向两边推出最近的音量；识别、回复时是固定节奏的动画
Item {
    id: root
    property int mode: Backend.Idle
    property real level: 0
    property bool canceling: false

    readonly property int half: 20          // 中间一条，两边各 half 条
    readonly property bool animated: mode === Backend.Recording || mode === Backend.Recognizing || mode === Backend.Replying
    property var heights: []                // 下标是离中间的距离，0–1
    property real phase: 0

    onModeChanged: { heights = []; phase = 0 }

    Timer {
        interval: 66
        repeat: true
        running: root.animated && root.visible
        onTriggered: {
            const next = []
            root.phase += 1
            if (root.mode === Backend.Recording) {
                next.push(root.level)
                for (let i = 0; i < root.half; ++i)
                    next.push((root.heights[i] || 0) * 0.97)
            } else if (root.mode === Backend.Recognizing) {
                // 一个小波峰反复向外走
                for (let i = 0; i <= root.half; ++i)
                    next.push(Math.max(0, 0.45 * Math.cos((i - root.phase * 0.9) * 0.3)))
            } else {
                const t = root.phase
                for (let i = 0; i <= root.half; ++i)
                    next.push((0.35 + 0.3 * Math.sin(t * 0.55 + i * 0.9) * Math.sin(t * 0.21 - i * 0.35)) * (1 - i / (root.half + 6)))
            }
            root.heights = next
        }
    }

    Row {
        anchors.centerIn: parent
        spacing: 8
        Repeater {
            model: root.half * 2 + 1
            Rectangle {
                readonly property int distance: Math.abs(index - root.half)
                anchors.verticalCenter: parent.verticalCenter
                width: 8
                height: 8 + Math.min(1, root.heights[distance] || 0) * (root.height - 8)
                radius: 4
                color: root.mode === Backend.Recording ? (root.canceling ? Theme.secondary : Theme.record)
                     : root.mode === Backend.Error ? Theme.record
                     : root.mode === Backend.Idle ? Theme.secondary : Theme.primary
                opacity: root.animated ? 1 - 0.6 * distance / root.half : 0.25
                Behavior on height { NumberAnimation { duration: 70 } }
            }
        }
    }
}
