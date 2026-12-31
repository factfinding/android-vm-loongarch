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
        keyMapping: Backend.keyMapping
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

    // The keys of the mapping, small on the picture
    Item {
        id: hints

        readonly property rect pr: view.pictureRect

        anchors.fill: view
        visible: Backend.keyHints && view.mappingOn && !editor.visible && view.hasPicture
        opacity: 0.55

        component Hint: Rectangle {
            property string text
            property real cx
            property real cy

            x: cx - width / 2
            y: cy - height / 2
            width: Math.max(24, label.implicitWidth + 10)
            height: 24
            radius: 12
            color: "#1a1e22"
            border.width: 1
            border.color: "white"

            Text {
                id: label

                anchors.centerIn: parent
                text: parent.text
                color: "white"
                font.pixelSize: Theme.small
            }
        }

        Repeater {
            model: view.keyMapping

            delegate: Item {
                id: h

                required property var modelData
                readonly property real cx: hints.pr.x + modelData.x * hints.pr.width
                readonly property real cy: hints.pr.y + modelData.y * hints.pr.height
                readonly property real r: (modelData.size || 0) * hints.pr.height

                Hint {
                    visible: h.modelData.kind !== "stick"
                    cx: h.cx
                    cy: h.cy
                    text: view.keyName(h.modelData.key || 0)
                }
                Repeater {
                    model: h.modelData.kind === "stick" ? [["up", 0, -1], ["left", -1, 0], ["down", 0, 1], ["right", 1, 0]] : []

                    delegate: Hint {
                        required property var modelData

                        cx: h.cx + modelData[1] * h.r
                        cy: h.cy + modelData[2] * h.r
                        text: view.keyName(h.modelData[modelData[0]] || 0)
                    }
                }
            }
        }
    }

    // What the mapping does now
    Rectangle {
        readonly property string text: view.aiming ? "鼠标正在控制视角，按 Esc 退出"
            : !view.mappingOn && !editor.visible && view.keyMapping.length > 0 ? "按键映射已暂停，按 F12 恢复" : ""

        visible: text !== ""
        anchors.horizontalCenter: view.horizontalCenter
        y: 12
        width: chip.implicitWidth + 24
        height: 30
        radius: 15
        color: "#cc1a1e22"

        Text {
            id: chip

            anchors.centerIn: parent
            text: parent.text
            color: Theme.barText
            font.pixelSize: Theme.small
        }
    }

    KeyEditor {
        id: editor

        objectName: "keyEditor"
        anchors.fill: view
        view: view
        onClosed: {
            view.mappingOn = true
            view.forceActiveFocus()
        }
    }

    // Android's screen has gone dark: a click or a key turns it on.
    MouseArea {
        id: dark

        objectName: "wake"
        anchors.fill: view
        visible: !Backend.screenOn && Backend.screenReady && !editor.visible
        acceptedButtons: Qt.AllButtons
        onVisibleChanged: visible ? forceActiveFocus() : view.forceActiveFocus()
        onPressed: Backend.wake()
        onWheel: Backend.wake()
        Keys.onPressed: event => {
            Backend.wake()
            event.accepted = true
        }

        Rectangle {
            anchors.fill: parent
            color: "black"
        }
        Text {
            anchors.centerIn: parent
            text: "安卓的屏幕已熄灭，点一下或按任意键叫醒"
            color: Theme.barText
            font.pixelSize: Theme.normal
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
                // Eleven of them, also in a low window
                implicitHeight: Math.min(38, (bar.height - 64) / 11)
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
            Tool {
                text: Backend.foregroundPackage !== "" ? "按键映射" : "按键映射（先打开一个应用）"
                iconName: "keyboard"
                enabled: view.hasPicture && Backend.screenReady && Backend.foregroundPackage !== ""
                onClicked: {
                    if (editor.visible)
                        return
                    view.mappingOn = false
                    editor.open()
                }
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

    // While aiming the mouse belongs to the game: hidden, and nothing else gets it.
    MouseArea {
        anchors.fill: parent
        visible: view.aiming
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.BlankCursor
        onPressed: mouse => view.aimButton(mouse.button, true)
        onReleased: mouse => view.aimButton(mouse.button, false)
        onPositionChanged: mouse => view.aimPointer(mapToGlobal(mouse.x, mouse.y))
        onWheel: wheel => wheel.accepted = true
    }
}
