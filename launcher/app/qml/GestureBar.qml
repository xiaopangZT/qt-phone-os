import QtQuick 2.15
import "."

// 屏幕底部的手势条：从这里向上滑动超过阈值即触发 swipedUp。
Item {
    id: root
    signal swipedUp()

    height: Theme.gestureBarHeight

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

    DragHandler {
        id: drag
        target: null
        yAxis.enabled: true
        xAxis.enabled: false
        onActiveChanged: {
            if (!active && -translation.y > Theme.gestureSwipeThreshold)
                root.swipedUp()
        }
    }
}
