import QtQuick 2.15
import "."

NavPage {
    id: root
    title: "WLAN"
    signal infoRequested()
    signal passwordRequested(string key, string ssid)
    signal forgetRequested(int netId, string ssid)
    signal notice(string text)

    readonly property bool listsVisible: wifi.available && wifi.enabled

    Component.onCompleted: wifi.setPageActive(true)
    Component.onDestruction: wifi.setPageActive(false)

    actions: [
        Item {
            width: 88; height: 88
            IconButton {
                visible: !wifi.scanning
                enabled: root.listsVisible && !wifi.busy
                icon: "refresh"
                onClicked: wifi.scan()
            }
            Spinner { anchors.centerIn: parent; running: wifi.scanning }
        },
        IconButton { icon: "info"; enabled: root.listsVisible; onClicked: root.infoRequested() }
    ]

    Column {
        id: top
        x: Theme.margin
        y: 8
        width: parent.width - 2 * Theme.margin

        Card {
            SettingRow {
                height: 96
                title: "WLAN"
                IosSwitch {
                    checked: wifi.enabled
                    enabled: wifi.available && !wifi.busy
                    onToggled: wifi.enabled = value
                }
            }
        }
        Text {
            width: parent.width
            visible: !root.listsVisible
            topPadding: 20
            leftPadding: 28
            rightPadding: 28
            wrapMode: Text.Wrap
            font.pixelSize: Theme.smallSize
            color: Theme.secondary
            text: !wifi.available ? "WLAN 服务没有运行，正在重试…"
                                  : "WLAN 已关闭。重启设备后会自动打开并重新连接。"
        }

        // 1. 已连接的网络（最多一行，不需要滚动）
        SectionLabel { visible: root.listsVisible; text: "已连接的网络" }
        Card {
            visible: root.listsVisible
            NetworkRow {
                visible: !!wifi.current.ssid
                ssid: wifi.current.ssid || ""
                subtitle: wifi.current.address ? wifi.current.address : "正在获取 IP 地址…"
                bars: wifi.current.bars || 0
                secured: !!wifi.current.secured
                checked: true
                showInfo: true
                onClicked: root.infoRequested()
                onInfoClicked: root.infoRequested()
            }
            Placeholder {
                visible: !wifi.current.ssid
                text: wifi.connectingSsid !== "" ? "正在连接“" + wifi.connectingSsid + "”…"
                    : wifi.busy ? "正在恢复原来的网络…" : "未连接"
            }
        }

        // 2. 已保存的网络，最多显示 3 行，多出的在区域内滚动
        SectionLabel { visible: root.listsVisible; text: "已保存的网络" }
        Card {
            visible: root.listsVisible
            ListView {
                id: savedList
                width: parent.width
                height: Math.min(count, 3) * 96
                visible: count > 0
                clip: true
                pressDelay: 60
                boundsBehavior: Flickable.DragAndOvershootBounds
                model: wifi.savedNetworks
                delegate: NetworkRow {
                    width: savedList.width
                    ssid: model.ssid
                    subtitle: model.inRange ? "" : "不在范围内"
                    bars: model.bars
                    secured: model.secured
                    inRange: model.inRange
                    connecting: wifi.connectingKey === model.key
                    interactive: !wifi.busy
                    showInfo: true
                    // 按位置判断：列表增量移动行之后，index 偶尔没有更新
                first: y <= savedList.originY + 1
                last: y + height >= savedList.originY + savedList.contentHeight - 1
                    onClicked: {
                        if (model.inRange)
                            wifi.connectSaved(model.netId)
                        else
                            root.notice("“" + model.ssid + "”不在范围内")
                    }
                    onInfoClicked: root.forgetRequested(model.netId, model.ssid)
                }
                ScrollHint { list: savedList }
            }
            Placeholder { visible: savedList.count === 0; text: "没有其他已保存的网络" }
        }
        SectionLabel { visible: root.listsVisible; text: "其他网络" }
    }

    // 3. 扫描到的网络，占满剩余空间
    Card {
        visible: root.listsVisible
        x: Theme.margin
        width: parent.width - 2 * Theme.margin
        anchors.top: top.bottom
        height: Math.min(parent.height - top.y - top.height - 24, Math.max(1, foundList.count) * 96)

        ListView {
            id: foundList
            width: parent.width
            height: count > 0 ? parent.parent.height : 0
            clip: true
            pressDelay: 60
            boundsBehavior: Flickable.DragAndOvershootBounds
            model: wifi.foundNetworks
            delegate: NetworkRow {
                width: foundList.width
                ssid: model.ssid
                bars: model.bars
                secured: model.secured
                connecting: wifi.connectingKey === model.key
                interactive: !wifi.busy
                showConnect: true
                // 按位置判断：列表增量移动行之后，index 偶尔没有更新
                first: y <= foundList.originY + 1
                last: y + height >= foundList.originY + foundList.contentHeight - 1
                onClicked: {
                    if (!model.supported)
                        root.notice("暂不支持这种加密方式（企业级或 WEP）")
                    else if (model.secured)
                        root.passwordRequested(model.key, model.ssid)
                    else
                        wifi.connectNew(model.key, "")
                }
            }
            ScrollHint { list: foundList }
        }
        Placeholder {
            visible: foundList.count === 0
            text: wifi.scanning ? "正在搜索…" : "没有找到其他网络"
        }
    }

    component Placeholder: Text {
        width: parent.width
        height: 96
        leftPadding: 28
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
        font.pixelSize: Theme.bodySize
        color: Theme.secondary
    }

    // 内容放不下时显示的细滚动条
    component ScrollHint: Rectangle {
        property ListView list
        parent: list
        visible: list.contentHeight > list.height + 1
        x: list.width - 10
        y: 6 + list.visibleArea.yPosition * (list.height - 12)
        width: 6
        height: Math.max(30, list.visibleArea.heightRatio * (list.height - 12))
        radius: 3
        color: "#40000000"
        opacity: list.moving ? 1 : 0.45
        Behavior on opacity { NumberAnimation { duration: 200 } }
    }
}
