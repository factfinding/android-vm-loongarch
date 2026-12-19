// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

Button {
    id: b

    property string iconName
    property bool primary: false
    property bool danger: false
    readonly property color ink: primary ? Theme.accentText : danger ? Theme.error : Theme.text

    implicitHeight: 36
    leftPadding: 16
    rightPadding: 16
    font.pixelSize: Theme.normal
    opacity: enabled ? 1 : 0.45
    Accessible.name: text

    contentItem: Row {
        spacing: 8

        Icon {
            visible: b.iconName !== ""
            name: b.iconName
            color: b.ink
            size: 18
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: b.text
            font: b.font
            color: b.ink
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    background: Rectangle {
        radius: 8
        color: b.primary ? Theme.accent : Theme.raised
        border.width: b.visualFocus ? 2 : 0
        border.color: b.primary ? Theme.text : Theme.accent

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: b.primary && !Theme.dark ? "white" : Theme.text
            opacity: b.down ? 0.16 : b.hovered ? 0.08 : 0
        }
    }
}
