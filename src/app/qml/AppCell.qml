// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: cell

    required property string packageName
    required property string label
    required property string iconSource
    required property bool system

    signal menu()

    text: label
    onClicked: Backend.launch(packageName)
    onPressAndHold: menu()

    contentItem: Column {
        topPadding: 8
        spacing: 8

        AppIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            source: cell.iconSource
            label: cell.label
        }
        Text {
            width: parent.width
            text: cell.label
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: Theme.small
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: Theme.text
        opacity: cell.down ? 0.1 : cell.hovered || cell.visualFocus ? 0.05 : 0
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: cell.menu()
    }
}
