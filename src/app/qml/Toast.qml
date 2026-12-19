// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

// A message at the lower edge that goes away by itself
Rectangle {
    id: t

    property bool error: false

    function show(text, isError) {
        label.text = text
        error = isError
        opacity = 1
        timer.interval = isError ? 10000 : 4000
        timer.restart()
    }

    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 24
    width: Math.min(label.implicitWidth + 62, parent.width - 48)
    height: label.implicitHeight + 22
    radius: Theme.radius
    color: "#262c31"
    border.color: "#3b444b"
    opacity: 0
    visible: opacity > 0
    z: 100

    Behavior on opacity { NumberAnimation { duration: 150 } }

    Icon {
        x: 14
        y: 11
        size: 18
        name: t.error ? "error" : "check"
        color: t.error ? "#f0776c" : "#35b58c"
    }
    Text {
        id: label

        objectName: "toastText"
        x: 42
        y: 11
        width: parent.width - 62
        textFormat: Text.PlainText
        color: "#e7eaec"
        font.pixelSize: 13
        wrapMode: Text.Wrap
        maximumLineCount: 8
        elide: Text.ElideRight
    }
    Timer {
        id: timer

        onTriggered: t.opacity = 0
    }
    TapHandler { onTapped: t.opacity = 0 }
}
