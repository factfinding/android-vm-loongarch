// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The icon of an app, or the first letter of its name
Item {
    id: a

    property string source
    property string label

    implicitWidth: 56
    implicitHeight: 56

    Rectangle {
        anchors.fill: parent
        visible: picture.status !== Image.Ready
        radius: width * 0.24
        color: Theme.accentSoft

        Text {
            anchors.centerIn: parent
            text: a.label.slice(0, 1)
            textFormat: Text.PlainText
            color: Theme.accent
            font.pixelSize: parent.height * 0.42
            font.weight: Font.DemiBold
        }
    }
    Image {
        id: picture

        anchors.fill: parent
        source: a.source
        sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
        asynchronous: true
    }
}
