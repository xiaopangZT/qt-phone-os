import QtQuick 2.15
import "."

// 程序生成的默认壁纸，不依赖图片素材。
Item {
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.wallpaperTop }
            GradientStop { position: 1.0; color: Theme.wallpaperBottom }
        }
    }
    Repeater {
        model: [
            { x: 0.15, y: 0.20, r: 0.55, o: 0.10 },
            { x: 0.85, y: 0.55, r: 0.45, o: 0.08 },
            { x: 0.30, y: 0.90, r: 0.40, o: 0.06 }
        ]
        Rectangle {
            readonly property real d: modelData.r * parent.width
            width: d; height: d; radius: d / 2
            x: modelData.x * parent.width - d / 2
            y: modelData.y * parent.height - d / 2
            color: Theme.wallpaperGlow
            opacity: modelData.o
        }
    }
}
