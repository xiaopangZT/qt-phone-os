import QtQuick 2.15
import "."

Item {
    id: root
    property url iconUrl
    property string label
    property bool editing: false     // 编辑态：抖动，可卸载的显示删除按钮
    property bool removable: true
    property bool showLabel: true    // Dock 里不显示名字
    signal clicked()
    signal longPressed()
    signal removeClicked()

    Column {
        id: body
        anchors.centerIn: parent
        spacing: 16
        scale: tap.pressed && !root.editing ? 0.88 : 1.0
        Behavior on scale { NumberAnimation { duration: Theme.animFast; easing.type: Easing.OutBack; easing.overshoot: Theme.bounceOvershoot } }

        // 编辑态抖动；起始方向按位置错开，免得所有图标同步摆动
        rotation: 0
        SequentialAnimation on rotation {
            running: root.editing
            loops: Animation.Infinite
            alwaysRunToEnd: true
            NumberAnimation { from: 0; to: (root.x + root.y) % 2 ? 2 : -2; duration: 70 }
            NumberAnimation { to: (root.x + root.y) % 2 ? -2 : 2; duration: 140 }
            NumberAnimation { to: 0; duration: 70 }
        }

        Item {
            width: Theme.iconSize
            height: Theme.iconSize
            anchors.horizontalCenter: parent.horizontalCenter
            Image {
                id: iconImage
                anchors.fill: parent
                source: root.iconUrl
                visible: false   // 由下面的圆角遮罩显示
                sourceSize: Qt.size(Theme.iconSize, Theme.iconSize)
                smooth: true
            }
            RoundedMask {
                anchors.fill: parent
                source: iconImage
                radius: Theme.iconSize * Theme.iconRadiusRatio
                visible: iconImage.status === Image.Ready
            }
            // 无图标时的占位
            Rectangle {
                anchors.fill: parent
                radius: Theme.iconSize * Theme.iconRadiusRatio
                color: "#8e8e93"
                visible: iconImage.status !== Image.Ready   // 没有图标或加载失败
                Text {
                    anchors.centerIn: parent
                    text: root.label.length > 0 ? root.label.charAt(0) : "?"
                    color: "white"
                    font.pixelSize: Theme.iconSize * 0.45
                    font.bold: true
                }
            }
        }
        Text {
            width: Theme.iconSize + 60
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            visible: root.showLabel
            elide: Text.ElideRight
            text: root.label
            color: Theme.iconLabelColor
            font.pixelSize: Theme.iconLabelSize
            style: Text.Raised
            styleColor: "#40000000"
        }
    }

    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds  // 独占，不让桌面背景的点击也触发
        longPressThreshold: 0.6
        onTapped: if (!root.editing) root.clicked()
        onLongPressed: root.longPressed()
    }

    // 删除按钮（图标左上角）
    Rectangle {
        visible: root.editing && root.removable
        x: body.x + (body.width - Theme.iconSize) / 2 - width / 3
        y: body.y - height / 3
        width: 64
        height: 64
        radius: width / 2
        color: "#e6e5e5ea"
        border.color: "#33000000"
        border.width: 1
        scale: removeTap.pressed ? 0.85 : 1
        Rectangle {
            anchors.centerIn: parent
            width: 30
            height: 6
            radius: 3
            color: "#1c1c1e"
        }
        TapHandler {
            id: removeTap
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: root.removeClicked()
        }
    }
}
