import QtQuick 2.15
import "."

// 屏幕底部的手势条：
// - 向上滑动超过阈值后松手：swipedUp
// - 向上滑过 gestureHoldThreshold 后停住 gestureHoldMs：heldUp（之后松手不再触发 swipedUp）
Item {
    id: root
    signal swipedUp()
    signal heldUp()

    height: Theme.gestureBarHeight

    property bool held: false
    property real anchorY: 0   // 停住检测的参考点：手指移动超过 gestureHoldSlop 就重新计时

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: drag.active ? Math.min(0, drag.translation.y) * 0.3 : 0
        width: Theme.gestureHandleWidth
        height: Theme.gestureHandleHeight
        radius: height / 2
        color: "#cc1c1c1e"
        border.color: "#80ffffff"
        border.width: 1
    }

    Timer {
        id: holdTimer
        interval: Theme.gestureHoldMs
        onTriggered: {
            if (drag.active && -drag.translation.y > Theme.gestureHoldThreshold) {
                root.held = true
                root.heldUp()
            }
        }
    }

    DragHandler {
        id: drag
        target: null
        yAxis.enabled: true
        xAxis.enabled: false
        onTranslationChanged: {
            if (!active || root.held)
                return
            if (Math.abs(translation.y - root.anchorY) > Theme.gestureHoldSlop) {
                root.anchorY = translation.y
                holdTimer.restart()
            }
        }
        onActiveChanged: {
            if (active) {
                root.held = false
                root.anchorY = 0
                return
            }
            holdTimer.stop()
            if (!root.held && -translation.y > Theme.gestureSwipeThreshold)
                root.swipedUp()
        }
    }
}
