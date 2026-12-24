import QtQuick 2.15
import Assistant 1.0
import "."

// 按住说话的圆形按钮。外观只由 mode（后端状态）决定，这里只负责识别手势
Item {
    id: root
    property int mode: Backend.Idle
    property bool canceling: false          // 已上滑超过 cancelDistance
    readonly property int cancelDistance: 150
    readonly property bool recording: mode === Backend.Recording

    signal started()
    signal finished()
    signal canceled()

    width: 220
    height: 220

    // 扩散波纹
    Repeater {
        model: 3
        Rectangle {
            id: ripple
            anchors.centerIn: parent
            width: root.width; height: width; radius: width / 2
            color: root.canceling ? Theme.secondary : Theme.record
            opacity: 0
            SequentialAnimation {
                running: root.recording
                onStopped: { ripple.opacity = 0; ripple.scale = 1 }
                PauseAnimation { duration: index * 600 }
                ParallelAnimation {
                    loops: Animation.Infinite
                    NumberAnimation { target: ripple; property: "scale"; from: 0.92; to: 1.6; duration: 1800; easing.type: Easing.OutCubic }
                    NumberAnimation { target: ripple; property: "opacity"; from: 0.32; to: 0; duration: 1800; easing.type: Easing.OutCubic }
                }
            }
        }
    }
    // 回复中的呼吸光圈
    Rectangle {
        id: halo
        anchors.centerIn: parent
        width: root.width + 44; height: width; radius: width / 2
        color: Theme.primary
        opacity: root.mode === Backend.Replying ? 0.16 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        SequentialAnimation on scale {
            running: root.mode === Backend.Replying
            loops: Animation.Infinite
            NumberAnimation { from: 0.94; to: 1.06; duration: 900; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1.06; to: 0.94; duration: 900; easing.type: Easing.InOutSine }
        }
    }
    Image {
        anchors.centerIn: parent
        visible: !Theme.dark
        opacity: root.recording ? 0.5 : 1
        source: "qrc:/images/shadow-circle.png"
    }

    Rectangle {
        id: circle
        width: root.width; height: width; radius: width / 2
        readonly property bool solid: root.mode === Backend.Idle || root.recording || root.mode === Backend.Replying
        color: root.recording ? (root.canceling ? Theme.secondary : Theme.record) : solid ? Theme.primary : Theme.card
        border.width: root.mode === Backend.Error ? 6 : 0
        border.color: Theme.record
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        scale: root.recording ? 0.92 : 1
        Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: root.recording ? Easing.OutCubic : Easing.OutBack } }

        Icon {
            anchors.centerIn: parent
            size: 88
            name: root.recording && root.canceling ? "x"
                : root.mode === Backend.Recognizing || root.mode === Backend.Replying ? "audio-lines"
                : root.mode === Backend.Error ? "rotate-cw" : "mic"
            color: circle.solid ? "white" : root.mode === Backend.Error ? Theme.record : Theme.primary
        }
        // 识别中的旋转圆弧：只画一次，之后只旋转
        Canvas {
            id: spinner
            anchors.fill: parent
            anchors.margins: 8
            visible: root.mode === Backend.Recognizing
            property color stroke: Theme.primary
            onStrokeChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.lineWidth = 8
                c.lineCap = "round"
                c.strokeStyle = stroke
                c.arc(width / 2, height / 2, width / 2 - 6, 0, Math.PI * 0.6)
                c.stroke()
            }
            RotationAnimation on rotation {
                running: spinner.visible
                loops: Animation.Infinite
                from: 0; to: 360; duration: 1000
            }
        }
    }

    // 出错时左右晃一下
    transform: Translate { id: shift }
    SequentialAnimation {
        id: shake
        NumberAnimation { target: shift; property: "x"; to: -14; duration: 60 }
        NumberAnimation { target: shift; property: "x"; to: 12; duration: 80 }
        NumberAnimation { target: shift; property: "x"; to: -6; duration: 70 }
        NumberAnimation { target: shift; property: "x"; to: 0; duration: 60 }
    }
    onModeChanged: {
        if (mode === Backend.Error)
            shake.restart()
        if (mode !== Backend.Recording)
            canceling = false
    }

    MouseArea {
        id: area
        anchors.fill: parent
        preventStealing: true
        property real pressY: 0

        onPressed: {
            const dx = mouse.x - width / 2, dy = mouse.y - height / 2
            if (dx * dx + dy * dy > width * width / 4) {
                mouse.accepted = false  // 点在圆外的四角
                return
            }
            pressY = mouse.y
            root.canceling = false
            root.started()
        }
        onPositionChanged: if (root.recording) root.canceling = pressY - mouse.y > root.cancelDistance
        onReleased: root.canceling ? root.canceled() : root.finished()
        onCanceled: root.canceled()   // 触摸被系统打断
    }
    // 应用被切到后台时收不到松手事件
    Connections {
        target: Qt.application
        function onStateChanged() {
            if (area.pressed && Qt.application.state !== Qt.ApplicationActive)
                root.canceled()
        }
    }
}
