// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

AppWindow {
    id: w

    readonly property bool full: visibility === Window.FullScreen
    readonly property int barWidth: 48
    property int before: Window.Windowed

    signal openHome()

    // Android's screen in its own size, or smaller when it would not fit
    function fit() {
        const s = view.hasPicture ? view.screenSize : Qt.size(Backend.settings.width, Backend.settings.height)
        const ratio = Screen.devicePixelRatio
        const scale = Math.min(1 / ratio, Screen.desktopAvailableWidth * 0.85 / s.width, Screen.desktopAvailableHeight * 0.85 / s.height)
        width = Math.round(s.width * scale) + barWidth
        height = Math.round(s.height * scale)
    }
    function toggleFull() {
        if (full) {
            visibility = before
        } else {
            before = visibility
            visibility = Window.FullScreen
        }
    }

    title: (Backend.foreground !== "" ? Backend.foreground + " - " : "") + Backend.appName
    color: "black"
    minimumWidth: 320
    minimumHeight: 330
    Component.onCompleted: fit()
    onActiveChanged: if (active) Backend.shareClipboard()

    Shortcut {
        sequence: "F11"
        onActivated: w.toggleFull()
    }

    VmView {
        id: view

        property real shape: 0

        objectName: "view"
        anchors.fill: parent
        anchors.rightMargin: w.full ? 0 : w.barWidth
        focus: true
        display: Backend.display
        screenRotation: Backend.screenRotation
        onBackRequested: tapKey(158)
        // The window turns with Android's screen.
        onScreenSizeChanged: {
            if (screenSize.width <= 0)
                return
            const now = screenSize.width / screenSize.height
            if (Math.abs(now - shape) > 0.01 && w.visibility === Window.Windowed)
                w.fit()
            shape = now
        }
    }

    // While there is no picture of Android
    Rectangle {
        anchors.fill: view
        visible: !Backend.screenReady || !view.hasPicture || view.renderError !== ""
        color: "#14171a"

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 40)
            spacing: 20

            Rectangle {
                implicitWidth: 72
                implicitHeight: 72
                radius: 20
                color: Backend.active ? "#35b58c" : "#2a3037"
                Layout.alignment: Qt.AlignHCenter

                Icon {
                    anchors.centerIn: parent
                    name: "phone"
                    size: 38
                    color: Backend.active ? "#08211a" : "#98a2aa"
                }
            }
            Text {
                text: view.renderError !== "" ? view.renderError
                    : ["安卓已关机", "正在启动虚拟机", "安卓正在启动", "正在等待画面", "安卓正在关机"][Backend.phase]
                color: Theme.barText
                font.pixelSize: Theme.large
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Busy {
                visible: Backend.active && view.renderError === ""
                color: "#35b58c"
                Layout.alignment: Qt.AlignHCenter
            }
            AppButton {
                visible: !Backend.active
                primary: true
                text: "启动"
                iconName: "play"
                Layout.alignment: Qt.AlignHCenter
                onClicked: Backend.start()
            }
        }
    }

    // What is being sent to Android
    Rectangle {
        visible: Backend.transferText !== ""
        anchors.left: view.left
        anchors.bottom: view.bottom
        anchors.margins: 16
        width: 260
        height: transfer.implicitHeight + 24
        radius: Theme.radius
        color: "#e6262c31"

        ColumnLayout {
            id: transfer

            x: 14
            y: 12
            width: parent.width - 28
            spacing: 8

            Text {
                text: Backend.transferText
                textFormat: Text.PlainText
                color: Theme.barText
                font.pixelSize: Theme.small
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            Progress { value: Backend.transferProgress }
        }
    }

    DropArea {
        anchors.fill: view
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => Backend.sendFiles(drop.urls)

        Rectangle {
            anchors.fill: parent
            visible: parent.containsDrag
            color: "#cc14171a"

            Text {
                anchors.centerIn: parent
                text: "松开后发给安卓，APK 会直接安装"
                color: Theme.barText
                font.pixelSize: Theme.large
            }
        }
    }

    // In full screen the bar comes when the pointer is at the right edge.
    Item {
        anchors.right: parent.right
        width: 3
        height: parent.height
        visible: w.full

        HoverHandler { id: edge }
    }
    Rectangle {
        id: bar

        readonly property bool shown: !w.full || edge.hovered || inside.hovered

        x: shown ? parent.width - width : parent.width
        width: w.barWidth
        height: parent.height
        color: Theme.bar
        opacity: w.full ? 0.94 : 1

        Behavior on x {
            enabled: w.full
            NumberAnimation { duration: 120 }
        }
        HoverHandler { id: inside }

        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: 6
            anchors.bottomMargin: 6
            spacing: 2

            component Separator: Rectangle {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 4
                Layout.bottomMargin: 4
                implicitWidth: 22
                implicitHeight: 1
                color: "#3b444b"
            }
            component Tool: BarButton {
                Layout.alignment: Qt.AlignHCenter
                // Ten of them, also in a low window
                implicitHeight: Math.min(38, (bar.height - 64) / 10)
                enabled: view.hasPicture && Backend.screenReady
            }

            Tool {
                text: "返回（鼠标右键）"
                iconName: "back"
                onClicked: view.tapKey(158)
            }
            Tool {
                text: "主页"
                iconName: "circle"
                onClicked: view.tapKey(172)
            }
            Tool {
                text: "多任务"
                iconName: "square"
                enabled: Backend.phase === Backend.On
                onClicked: Backend.key("recents")
            }
            Separator {}
            Tool {
                text: "音量加"
                iconName: "volume-up"
                onClicked: view.tapKey(115)
            }
            Tool {
                text: "音量减"
                iconName: "volume-down"
                onClicked: view.tapKey(114)
            }
            Tool {
                text: "横竖屏"
                iconName: "rotate"
                enabled: Backend.phase === Backend.On
                onClicked: Backend.rotate()
            }
            Separator {}
            Tool {
                objectName: "screenshot"
                text: "截图"
                iconName: "camera"
                onClicked: Backend.screenshot(view)
            }
            Tool {
                text: w.full ? "退出全屏（F11）" : "全屏（F11）"
                iconName: w.full ? "window" : "fullscreen"
                enabled: true
                onClicked: w.toggleFull()
            }
            Item { Layout.fillHeight: true }
            Tool {
                text: "应用和设置"
                iconName: "apps"
                enabled: true
                onClicked: w.openHome()
            }
            Tool {
                text: "关机"
                iconName: "power"
                enabled: Backend.active && Backend.phase !== Backend.Stopping
                onClicked: w.confirm.ask({
                    title: "关闭安卓？",
                    text: "正在运行的应用会关闭。",
                    yes: "关机",
                    onYes: () => Backend.stop()
                })
            }
        }
    }
}
