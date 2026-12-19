// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Layouts

Rectangle {
    property real value: 0

    Layout.fillWidth: true
    implicitHeight: 6
    radius: 3
    color: Theme.raised

    Rectangle {
        width: Math.max(6, parent.width * Math.min(1, parent.value))
        height: parent.height
        radius: 3
        color: Theme.accent
    }
}
