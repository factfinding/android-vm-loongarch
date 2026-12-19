// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

// A line of text that is taken when the user leaves it or presses Enter
TextField {
    id: f

    property string value

    signal chosen(string value)

    implicitWidth: 210
    implicitHeight: 36
    leftPadding: 12
    font.pixelSize: Theme.normal
    color: Theme.text
    placeholderTextColor: Theme.faint
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    selectByMouse: true
    text: value
    onValueChanged: text = value
    onEditingFinished: if (text !== value) chosen(text)

    background: Rectangle {
        radius: 8
        color: Theme.raised
        border.width: f.activeFocus ? 2 : 0
        border.color: Theme.accent
    }
}
