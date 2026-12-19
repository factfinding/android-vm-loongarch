// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

Switch {
    id: s

    property bool value

    signal chosen(bool value)

    checked: value
    onValueChanged: checked = value
    onToggled: chosen(checked)
    padding: 0
    implicitWidth: 42
    implicitHeight: 24

    indicator: Rectangle {
        implicitWidth: 42
        implicitHeight: 24
        radius: 12
        color: s.checked ? Theme.accent : Theme.raised
        border.width: s.visualFocus ? 2 : 1
        border.color: s.visualFocus ? Theme.text : s.checked ? Theme.accent : Theme.faint

        Rectangle {
            x: s.checked ? 21 : 4
            y: 4
            width: 16
            height: 16
            radius: 8
            color: s.checked ? Theme.accentText : Theme.faint

            Behavior on x { NumberAnimation { duration: 90 } }
        }
    }
    contentItem: Item {}
}
