import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.VirtualKeyboard 2.15

// 应用主窗口。子项放进内容区；内容区避开底部系统手势条和弹出的软键盘。
Window {
    id: root

    default property alias content: contentArea.data
    // 系统手势条占用的底部高度（逻辑像素）
    readonly property int bottomInset: 48
    readonly property bool keyboardVisible: Qt.inputMethod.visible

    visible: true
    width: 1080
    height: 1240
    color: "#f2f2f7"
    title: phoneApp.appId !== "" ? phoneApp.appId : "phone-app"

    Item {
        id: contentArea
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: root.keyboardVisible ? inputPanel.top : parent.bottom
        anchors.bottomMargin: root.keyboardVisible ? 0 : root.bottomInset
    }

    InputPanel {
        id: inputPanel
        z: 100
        width: parent.width
        // 停在系统手势条上方，否则手势条会挡住最下面一排键
        y: root.keyboardVisible ? parent.height - height - root.bottomInset : parent.height
        Behavior on y { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
    }
}
