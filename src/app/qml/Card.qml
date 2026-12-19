// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Layouts

Rectangle {
    default property alias content: column.data
    property string title

    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 32
    radius: Theme.radius
    color: Theme.surface
    border.color: Theme.line

    ColumnLayout {
        id: column

        x: 20
        y: 16
        width: Math.max(0, parent.width - 40)
        spacing: 12

        Text {
            visible: text !== ""
            text: title
            color: Theme.text
            font.pixelSize: Theme.normal
            font.weight: Font.DemiBold
        }
    }
}
