import QtQuick 2.15

// 切换城市时淡出，换成新城市的内容后淡入。
// 不用 Behavior：switching 变化时，它会先用旧的时长开始动画
Item {
    id: root
    readonly property bool switching: weather.switching

    onSwitchingChanged: switching ? fade(0, Theme.fadeOut) : fade(1, Theme.fadeIn)
    function fade(to, duration) {
        animation.stop()
        animation.to = to
        animation.duration = duration
        animation.start()
    }

    NumberAnimation { id: animation; target: root; property: "opacity" }
}
