import QtQuick 2.15
import "."

// 白色圆角分组卡片，子项竖向排列
Rectangle {
    default property alias content: column.data
    width: parent ? parent.width : 0
    implicitHeight: column.height
    height: implicitHeight
    radius: Theme.radius
    color: Theme.card

    Column {
        id: column
        width: parent.width
    }
}
