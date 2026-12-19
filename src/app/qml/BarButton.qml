// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

// A button of the bar beside Android's picture
AbstractButton {
    id: b

    property string iconName

    implicitWidth: 40
    implicitHeight: 38
    opacity: enabled ? 1 : 0.35
    // The keyboard stays with Android.
    focusPolicy: Qt.NoFocus
    Accessible.name: text

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: b.iconName
            color: Theme.barText
        }
    }
    background: Rectangle {
        radius: 8
        color: "white"
        opacity: b.down ? 0.2 : b.hovered ? 0.1 : 0
    }
    ToolTip {
        visible: b.hovered && b.text !== ""
        delay: 500
        x: -width - 6
        y: (b.height - height) / 2
        text: b.text
        font.pixelSize: Theme.small
    }
}
