import QtQuick 2.15

// 从底部滑出的城市面板，占屏幕 70%；键盘弹出时停在键盘上方，放不下就缩小。点遮罩或下拉面板顶部关闭
Item {
    id: root
    property bool shown: false
    property real bottomInset: 0
    property real keyboardInset: 0  // 键盘占用的底部高度，没有弹出时是 0
    readonly property int topGap: 40  // 键盘弹出时，面板上方至少留出的高度
    readonly property int candidateBarHeight: 40  // 中文候选栏在键盘上沿外面，实际高 36 px
    readonly property real panelHeight: Math.min(Math.round(height * 0.7), height - keyboardInset - topGap)
    readonly property real footerInset: keyboardInset > 0 ? candidateBarHeight : bottomInset
    readonly property int sectionHeight: 64

    onShownChanged: {
        list.openCityId = ""
        if (shown) {
            weather.setSearchText(search.typed)
            list.positionViewAtBeginning()
        } else {
            search.focus = false
            Qt.inputMethod.hide()
        }
        reportRows.restart()
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
        opacity: 0.45 * Math.max(0, (root.height - panel.y) / root.panelHeight)
    }
    MouseArea {
        anchors.fill: parent
        enabled: root.shown
        onClicked: root.shown = false
        onWheel: {}  // 不传给下面的预报列表
    }

    Rectangle {
        id: panel
        property real dragOffset: 0
        width: parent.width
        height: root.panelHeight + radius  // 底部的圆角藏在屏幕外
        y: (root.shown ? root.height - root.keyboardInset - root.panelHeight : root.height) + dragOffset
        visible: y < root.height
        onVisibleChanged: {
            if (!visible) {  // 完全关闭后再清空，免得列表在滑下去时变化
                search.text = ""
                weather.setSearchText("")
            }
        }
        radius: Theme.radius
        color: Theme.panel
        Behavior on y {
            enabled: !header.dragging
            NumberAnimation { duration: 250; easing.type: Easing.OutCubic }
        }

        MouseArea { anchors.fill: parent }  // 点面板空白处不关闭

        // 顶部：下拉关闭
        MouseArea {
            id: header
            property bool dragging: false
            property real startY: 0
            width: parent.width
            height: 104
            preventStealing: true
            onPressed: {
                startY = mapToItem(root, mouse.x, mouse.y).y
                dragging = true
            }
            onPositionChanged: panel.dragOffset = Math.max(0, mapToItem(root, mouse.x, mouse.y).y - startY)
            onReleased: finish()
            onCanceled: finish()
            function finish() {
                dragging = false  // 先恢复动画，再改位置
                if (panel.dragOffset > 120)
                    root.shown = false
                panel.dragOffset = 0
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 14
                width: 72
                height: 8
                radius: 4
                color: Theme.cardBorder
            }
            Text {
                x: Theme.margin
                anchors { bottom: parent.bottom; bottomMargin: 12 }
                text: "切换城市"
                font.pixelSize: 40
                font.weight: Font.Medium
                color: Theme.text
            }
        }

        Rectangle {
            id: searchBox
            anchors { left: parent.left; right: parent.right; margins: Theme.margin; top: header.bottom }
            height: 80
            radius: 24
            color: Theme.card

            Image {
                id: searchIcon
                x: 24
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 36
                sourceSize: Qt.size(width, height)
                source: "qrc:/icons/search.svg"
                opacity: 0.7
            }
            TextInput {
                id: search
                // 拼音输入法还没上屏的字母也算，一边打拼音一边筛选。输入法会用空格或撇号分隔音节，去掉
                readonly property string typed: text.slice(0, cursorPosition) + preeditText.replace(/[\s']/g, "") + text.slice(cursorPosition)
                onTypedChanged: {
                    // 点了城市后，搜索框失去焦点，输入法会把没上屏的拼音变成汉字。这时不能再筛选，否则选中的城市就不在列表里了
                    if (!root.shown)
                        return
                    list.openCityId = ""
                    weather.setSearchText(typed)
                    list.positionViewAtBeginning()
                }
                anchors { left: searchIcon.right; leftMargin: 16; right: clearButton.left; top: parent.top; bottom: parent.bottom }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                maximumLength: 40
                inputMethodHints: Qt.ImhNoAutoUppercase
                font.pixelSize: 34
                color: Theme.text
                selectionColor: Theme.cardBorder
                onAccepted: Qt.inputMethod.hide()
            }
            Text {
                anchors { left: search.left; right: search.right; verticalCenter: parent.verticalCenter }
                visible: search.typed === ""
                elide: Text.ElideRight
                text: "搜索城市：拼音、英文或中文"
                font.pixelSize: 34
                color: Theme.secondary
            }
            MouseArea {
                id: clearButton
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: 88
                visible: search.typed !== ""
                onClicked: {
                    Qt.inputMethod.reset()  // 丢掉还没上屏的拼音
                    search.text = ""
                }
                Image {
                    anchors.centerIn: parent
                    width: 36
                    height: 36
                    sourceSize: Qt.size(width, height)
                    source: "qrc:/icons/x.svg"
                }
            }
        }

        ListView {
            id: list
            property string openCityId: ""  // 露出“删除”的那一行
            anchors { left: parent.left; right: parent.right; top: searchBox.bottom }
            height: attribution.y - y
            clip: true
            boundsBehavior: Flickable.DragAndOvershootBounds
            model: weather.cities

            section.property: "section"
            section.delegate: Text {
                x: Theme.margin
                height: root.sectionHeight
                verticalAlignment: Text.AlignVCenter
                text: section
                font.pixelSize: 26
                color: Theme.secondary
            }
            delegate: CityRow {
                width: list.width
                height: 104
                open: list.openCityId === model.cityId
                onOpenRequested: list.openCityId = model.cityId
                onCloseRequested: list.openCityId = ""
                onClicked: {
                    if (list.openCityId !== "") {
                        list.openCityId = ""
                        return
                    }
                    root.shown = false  // 先关闭，重新排序就不会有动画
                    weather.selectCity(model.cityId)
                }
                onRemoveClicked: {
                    list.openCityId = ""
                    weather.removeCity(model.cityId)
                }
            }

            footer: Text {
                x: Theme.margin
                width: list.width - 2 * Theme.margin
                height: visible ? 104 : 0
                visible: text !== ""
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: weather.searchMessage
                font.pixelSize: 30
                color: Theme.secondary
            }

            move: Transition { enabled: root.shown; NumberAnimation { properties: "y"; duration: 200; easing.type: Easing.OutCubic } }
            displaced: Transition { enabled: root.shown; NumberAnimation { properties: "y"; duration: 200; easing.type: Easing.OutCubic } }

            onMovementStarted: openCityId = ""
            onContentYChanged: reportRows.start()
            onHeightChanged: reportRows.restart()
            onCountChanged: reportRows.restart()
        }

        // 列表里也有天气数据，同样要标注来源，链接按原样显示
        Text {
            id: attribution
            x: Theme.margin
            y: root.panelHeight - root.footerInset - height
            width: parent.width - 2 * Theme.margin
            height: 64
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignRight
            textFormat: Text.PlainText
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 16
            text: ["和风天气"].concat(weather.listAttributions).join("  ")
            font.pixelSize: Theme.smallSize
            color: Theme.secondary
        }
    }

    // 告诉控制器能看到哪几行。滚动时隔一会儿报告一次
    Timer {
        id: reportRows
        interval: 100
        onTriggered: {
            if (!root.shown) {
                weather.setVisibleRows(-1, -1)
                return
            }
            // 正好落在分组标题上时 indexAt() 返回 -1，往里挪一个标题的高度再找
            var top = Math.max(list.contentY, list.originY), bottom = list.contentY + list.height - 1
            var first = list.indexAt(0, top)
            if (first < 0)
                first = list.indexAt(0, top + root.sectionHeight)
            var last = list.indexAt(0, bottom)
            if (last < 0)
                last = list.indexAt(0, bottom - root.sectionHeight)
            weather.setVisibleRows(Math.max(first, 0), last < 0 ? list.count - 1 : last)
        }
    }
}
