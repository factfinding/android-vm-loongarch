// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Changes the key mapping of the application in front, over Android's picture
Item {
    id: e

    required property var view
    readonly property rect pr: view.pictureRect
    property int selected: -1
    // Which key of the selected control the next key press sets: key, kUp, kLeft, kDown or kRight
    property string field: "key"
    readonly property var current: selected >= 0 && selected < controls.count ? controls.get(selected) : null
    readonly property bool hasLook: {
        for (let i = 0; i < controls.count; i++) {
            if (controls.get(i).kind === "look")
                return true
        }
        return false
    }

    signal closed()

    function open() {
        controls.clear()
        for (const c of view.keyMapping)
            controls.append(Object.assign({key: 0, size: 0.1, speed: 1}, c, {px: c.x, py: c.y, kUp: c.up || 0, kLeft: c.left || 0, kDown: c.down || 0, kRight: c.right || 0}))
        selected = -1
        visible = true
        forceActiveFocus()
    }
    function close(save) {
        if (save) {
            const a = []
            for (let i = 0; i < controls.count; i++) {
                const c = controls.get(i)
                const o = {kind: c.kind, x: c.px, y: c.py}
                if (c.kind === "stick")
                    Object.assign(o, {up: c.kUp, left: c.kLeft, down: c.kDown, right: c.kRight, size: c.size})
                else if (c.kind === "look")
                    Object.assign(o, {key: c.key, size: c.size, speed: c.speed})
                else
                    o.key = c.key
                a.push(o)
            }
            Backend.setKeyMapping(a)
        }
        visible = false
        closed()
    }
    function add(kind) {
        const c = {kind: kind, px: 0.5, py: 0.5, key: 0, kUp: 0, kLeft: 0, kDown: 0, kRight: 0, size: 0.1, speed: 1}
        if (kind === "stick") {
            // W A S D
            Object.assign(c, {px: 0.18, py: 0.72, kUp: 17, kLeft: 30, kDown: 31, kRight: 32, size: 0.1})
        } else if (kind === "look") {
            // ` turns aiming on and off
            Object.assign(c, {px: 0.65, py: 0.45, key: 41, size: 0.2})
        }
        controls.append(c)
        select(controls.count - 1)
    }
    function select(i) {
        selected = i
        field = i >= 0 && controls.get(i).kind === "stick" ? "kUp" : "key"
        forceActiveFocus()
    }
    function setKey(k) {
        if (!current)
            return
        controls.setProperty(selected, field, k)
        if (current.kind === "stick") {
            const next = {kUp: "kLeft", kLeft: "kDown", kDown: "kRight", kRight: "kUp"}
            field = next[field]
        }
    }
    function resize(i, steps) {
        const c = controls.get(i)
        if (c.kind !== "tap")
            controls.setProperty(i, "size", Math.min(0.5, Math.max(0.03, c.size * Math.pow(1.1, steps))))
    }
    function name(k) {
        return k ? view.keyName(k) : "?"
    }

    visible: false
    focus: visible

    ListModel { id: controls }

    // Esc and Delete edit, F11 and F12 belong to the program; every other key goes to the control.
    Keys.onPressed: event => {
        event.accepted = true
        if (event.isAutoRepeat)
            return
        const k = event.nativeScanCode - 8
        if (k === 1)
            selected = -1
        else if (k === 111)
            remove()
        else if (k > 0 && k !== 87 && k !== 88)
            setKey(k)
    }
    function remove() {
        if (selected < 0)
            return
        controls.remove(selected)
        selected = -1
    }

    // Android's picture a little darker, and a click on it ends the selection
    Rectangle {
        x: e.pr.x
        y: e.pr.y
        width: e.pr.width
        height: e.pr.height
        color: "#55000000"

        MouseArea {
            anchors.fill: parent
            onPressed: e.select(-1)
        }
    }

    Repeater {
        model: controls

        delegate: Item {
            id: d

            required property int index
            required property string kind
            required property real px
            required property real py
            required property int key
            required property int kUp
            required property int kLeft
            required property int kDown
            required property int kRight
            required property real size
            readonly property bool chosen: e.selected === index
            readonly property real radius: kind === "tap" ? 24 : size * e.pr.height

            // The middle of the control on the screen
            readonly property real cx: e.pr.x + px * e.pr.width
            readonly property real cy: e.pr.y + py * e.pr.height

            // Stick and view: the room of the finger
            Rectangle {
                visible: d.kind !== "tap"
                x: d.cx - d.radius
                y: d.cy - d.radius
                width: d.radius * 2
                height: width
                radius: width / 2
                color: d.kind === "look" ? "#2235b58c" : "#33000000"
                border.width: 2
                border.color: d.chosen ? Theme.accent : "#aaffffff"
            }

            // Stick: its four keys
            Repeater {
                model: d.kind === "stick" ? ["kUp", "kLeft", "kDown", "kRight"] : []

                delegate: Rectangle {
                    required property string modelData
                    readonly property point offset: ({kUp: Qt.point(0, -1), kLeft: Qt.point(-1, 0), kDown: Qt.point(0, 1), kRight: Qt.point(1, 0)})[modelData]

                    x: d.cx + offset.x * d.radius - width / 2
                    y: d.cy + offset.y * d.radius - height / 2
                    width: Math.max(30, label.implicitWidth + 12)
                    height: 30
                    radius: 8
                    color: d.chosen && e.field === modelData ? Theme.accent : "#e61a1e22"
                    border.width: 1
                    border.color: "#aaffffff"

                    Text {
                        id: label

                        anchors.centerIn: parent
                        text: e.name(d[parent.modelData])
                        color: d.chosen && e.field === parent.modelData ? Theme.accentText : "white"
                        font.pixelSize: Theme.small
                    }
                    MouseArea {
                        anchors.fill: parent
                        onPressed: {
                            e.select(d.index)
                            e.field = parent.modelData
                        }
                    }
                }
            }

            // The middle: moves the control
            Rectangle {
                x: d.cx - width / 2
                y: d.cy - height / 2
                width: d.kind === "tap" ? Math.max(48, middle.implicitWidth + 16) : 40
                height: d.kind === "tap" ? 48 : 40
                radius: height / 2
                color: d.chosen ? Theme.accent : "#e61a1e22"
                border.width: 2
                border.color: d.chosen ? "white" : "#aaffffff"

                Text {
                    id: middle

                    anchors.centerIn: parent
                    text: d.kind === "tap" ? e.name(d.key) : d.kind === "look" ? e.name(d.key) : "移动"
                    color: d.chosen ? Theme.accentText : "white"
                    font.pixelSize: d.kind === "tap" ? Theme.normal : Theme.small
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property point grab

                    onPressed: mouse => {
                        e.select(d.index)
                        grab = Qt.point(mouse.x - width / 2, mouse.y - height / 2)
                    }
                    onPositionChanged: mouse => {
                        if (!pressed || e.pr.width <= 0)
                            return
                        const p = mapToItem(e, mouse.x - grab.x, mouse.y - grab.y)
                        controls.setProperty(d.index, "px", Math.min(1, Math.max(0, (p.x - e.pr.x) / e.pr.width)))
                        controls.setProperty(d.index, "py", Math.min(1, Math.max(0, (p.y - e.pr.y) / e.pr.height)))
                    }
                    onWheel: wheel => e.resize(d.index, wheel.angleDelta.y / 120)
                }
            }
        }
    }

    // What to do, and the buttons
    Rectangle {
        id: panel

        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        width: Math.min(parent.width - 24, column.implicitWidth + 28)
        height: column.implicitHeight + 24
        radius: Theme.radius
        color: "#f01a1e22"
        border.width: 1
        border.color: "#3b444b"

        // Not through to the picture
        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: column

            x: 14
            y: 12
            width: parent.width - 28
            spacing: 10

            RowLayout {
                spacing: 8

                Text {
                    text: "按键映射：" + (Backend.foreground || Backend.foregroundPackage)
                    color: Theme.barText
                    font.pixelSize: Theme.normal
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.maximumWidth: 220
                }
                Item { Layout.fillWidth: true }
                AppButton { text: "点按"; onClicked: e.add("tap") }
                AppButton { text: "方向键"; onClicked: e.add("stick") }
                AppButton { text: "视角"; enabled: !e.hasLook; onClicked: e.add("look") }
                AppButton { text: "删除"; danger: true; enabled: e.selected >= 0; onClicked: e.remove() }
            }
            Text {
                text: !e.current ? "点“点按”“方向键”或“视角”放一个控件，拖到游戏里的按钮上。F12 在玩的时候暂停或恢复映射。"
                    : e.current.kind === "tap" ? "按下键盘上的一个键，或者选一个鼠标键（鼠标键在视角模式下才起作用）。"
                    : e.current.kind === "stick" ? "点上、左、下、右的方框再按键，一次可以连着设四个。在“移动”上转滚轮改大小。"
                    : "按下开关视角模式的键。视角模式下鼠标转动视角，Esc 退出。在中间转滚轮改范围。"
                color: Theme.barText
                font.pixelSize: Theme.small
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.preferredWidth: 520
            }
            RowLayout {
                visible: !!e.current && e.current.kind === "tap"
                spacing: 8

                AppButton { text: "左键"; onClicked: e.setKey(0x110) }
                AppButton { text: "右键"; onClicked: e.setKey(0x111) }
                AppButton { text: "中键"; onClicked: e.setKey(0x112) }
            }
            RowLayout {
                visible: !!e.current && e.current.kind === "look"
                spacing: 8

                Text {
                    text: "速度 " + (e.current ? e.current.speed.toFixed(1) : "")
                    color: Theme.barText
                    font.pixelSize: Theme.small
                }
                AppButton { text: "慢一点"; onClicked: controls.setProperty(e.selected, "speed", Math.max(0.1, e.current.speed / 1.25)) }
                AppButton { text: "快一点"; onClicked: controls.setProperty(e.selected, "speed", Math.min(10, e.current.speed * 1.25)) }
            }
            RowLayout {
                spacing: 8

                Toggle {
                    value: Backend.keyHints
                    onChosen: v => Backend.keyHints = v
                }
                Text {
                    text: "玩的时候显示按键"
                    color: Theme.barText
                    font.pixelSize: Theme.small
                }
                Item { Layout.fillWidth: true }
                AppButton { text: "取消"; onClicked: e.close(false) }
                AppButton { text: "保存"; primary: true; onClicked: e.close(true) }
            }
        }
    }
}
