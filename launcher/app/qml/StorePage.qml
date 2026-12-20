import QtQuick 2.15
import Phone.Launcher 1.0
import "."

// 商店页面（Launcher 内置）。模型是 storeClient。
Rectangle {
    id: root
    color: Theme.storeBackground
    signal openRequested(string appId)
    signal uninstallRequested(string appId, string name)
    // 软键盘上沿（main.qml 提供；没有键盘时等于页面高度）
    property real keyboardTop: height
    property bool settingsOpen: false

    // 商店收起（回桌面、切到应用）时同时收起设置页
    onEnabledChanged: if (!enabled) settingsOpen = false
    onSettingsOpenChanged: {
        if (settingsOpen)
            settings.reset()
        else
            Qt.inputMethod.hide()
    }

    function formatSize(bytes) {
        if (bytes < 0) return ""
        if (bytes < 1024 * 1024) return Math.max(1, Math.round(bytes / 1024)) + " KB"
        return (bytes / 1024 / 1024).toFixed(1) + " MB"
    }

    // 标题栏
    Item {
        id: header
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 60
        height: 140

        Column {
            anchors.left: parent.left
            anchors.leftMargin: Theme.storeMargin
            anchors.right: settingsButton.left
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Text {
                text: "商店"
                font.pixelSize: 68
                font.bold: true
                color: Theme.storeText
            }
            Text {
                width: parent.width
                elide: Text.ElideMiddle
                text: storeClient.serverUrl || "未配置服务器"
                font.pixelSize: 26
                color: Theme.storeSecondaryText
            }
        }

        Rectangle {
            id: settingsButton
            anchors.right: refreshButton.left
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            width: 150
            height: 72
            radius: height / 2
            color: Theme.storeButton
            opacity: settingsTap.pressed ? 0.7 : 1
            Text {
                anchors.centerIn: parent
                text: "设置"
                font.pixelSize: 32
                font.bold: true
                color: Theme.storeAccent
            }
            TapHandler {
                id: settingsTap
                onTapped: root.settingsOpen = true
            }
        }

        Rectangle {
            id: refreshButton
            anchors.right: parent.right
            anchors.rightMargin: Theme.storeMargin
            anchors.verticalCenter: parent.verticalCenter
            width: 150
            height: 72
            radius: height / 2
            color: Theme.storeButton
            opacity: storeClient.loading ? 0.5 : (refreshTap.pressed ? 0.7 : 1)
            Text {
                anchors.centerIn: parent
                text: storeClient.loading ? "加载中" : "刷新"
                font.pixelSize: 32
                font.bold: true
                color: Theme.storeAccent
            }
            TapHandler {
                id: refreshTap
                enabled: !storeClient.loading
                onTapped: storeClient.refresh()
            }
        }
    }

    ListView {
        id: list
        anchors.top: header.bottom
        anchors.topMargin: 20
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.gestureBarHeight
        clip: true
        model: storeClient
        delegate: Item {
            width: list.width
            height: Theme.storeRowHeight + (model.installError ? 44 : 0)

            // 长按已安装的应用：卸载
            TapHandler {
                longPressThreshold: 0.6
                onLongPressed: {
                    if (model.state === StoreClient.Installed || model.state === StoreClient.UpdateAvailable)
                        root.uninstallRequested(model.appId, model.name)
                }
            }

            Image {
                id: icon
                x: Theme.storeMargin
                y: 30
                width: Theme.storeIconSize
                height: Theme.storeIconSize
                sourceSize: Qt.size(Theme.storeIconSize, Theme.storeIconSize)
                source: model.iconUrl
                asynchronous: true
                smooth: true
                Rectangle {
                    anchors.fill: parent
                    radius: width * 0.22
                    color: "#c7c7cc"
                    visible: icon.status !== Image.Ready
                    Text {
                        anchors.centerIn: parent
                        text: model.name.length > 0 ? model.name.charAt(0) : "?"
                        color: "white"
                        font.pixelSize: parent.width * 0.45
                        font.bold: true
                    }
                }
            }

            Column {
                anchors.left: icon.right
                anchors.leftMargin: 30
                anchors.right: button.left
                anchors.rightMargin: 24
                y: 34
                spacing: 6
                Text {
                    width: parent.width
                    text: model.name
                    font.pixelSize: 40
                    font.bold: true
                    color: Theme.storeText
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: model.version + "  ·  " + root.formatSize(model.size)
                    font.pixelSize: 28
                    color: Theme.storeSecondaryText
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: model.description
                    font.pixelSize: 28
                    color: Theme.storeSecondaryText
                    elide: Text.ElideRight
                    visible: text.length > 0
                }
                Text {
                    width: parent.width
                    text: model.installError
                    font.pixelSize: 26
                    color: Theme.storeError
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    visible: text.length > 0
                }
            }

            // 安装 / 打开 / 更新 按钮；安装中显示进度
            Rectangle {
                id: button
                readonly property bool installing: model.state === StoreClient.Busy
                anchors.right: parent.right
                anchors.rightMargin: Theme.storeMargin
                y: 30 + (Theme.storeIconSize - height) / 2
                width: 170
                height: 72
                radius: height / 2
                color: Theme.storeButton
                clip: true
                opacity: buttonTap.pressed ? 0.7 : 1

                Rectangle {
                    visible: button.installing
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: parent.width * model.progress
                    color: Theme.storeAccent
                    opacity: 0.35
                    Behavior on width { NumberAnimation { duration: 120 } }
                }
                Text {
                    anchors.centerIn: parent
                    font.pixelSize: 32
                    font.bold: true
                    color: Theme.storeAccent
                    text: button.installing ? (model.progress > 0 ? Math.round(model.progress * 100) + "%" : "…")
                        : model.state === StoreClient.Installed ? "打开"
                        : model.state === StoreClient.UpdateAvailable ? "更新"
                        : "获取"
                }
                TapHandler {
                    id: buttonTap
                    enabled: !button.installing
                    onTapped: {
                        if (model.state === StoreClient.Installed)
                            root.openRequested(model.appId)
                        else
                            storeClient.install(model.appId)
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.leftMargin: Theme.storeMargin + Theme.storeIconSize + 30
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.storeSeparator
            }
        }
    }

    Text {
        anchors.centerIn: list
        width: parent.width - 2 * Theme.storeMargin
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        visible: storeClient.count === 0
        font.pixelSize: 32
        color: storeClient.error ? Theme.storeError : Theme.storeSecondaryText
        text: storeClient.error ? storeClient.error
            : storeClient.loading ? "正在加载…"
            : "服务器上暂无适用于本机的应用"
    }

    // 设置子页：从右侧滑入，盖住列表
    StoreSettings {
        id: settings
        width: parent.width
        height: parent.height
        x: root.settingsOpen ? 0 : parent.width
        visible: x < parent.width
        enabled: root.settingsOpen
        keyboardTop: root.keyboardTop
        Behavior on x { NumberAnimation { duration: Theme.animNormal; easing.type: Easing.OutCubic } }
        onBackRequested: root.settingsOpen = false
    }
}
