// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Layouts

RowLayout {
    property string title
    property string detail

    Layout.fillWidth: true
    Layout.minimumHeight: 40
    spacing: 16

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3

        Text {
            text: title
            color: Theme.text
            font.pixelSize: Theme.normal
            Layout.fillWidth: true
        }
        Text {
            visible: text !== ""
            text: detail
            color: Theme.faint
            font.pixelSize: Theme.small
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
}
