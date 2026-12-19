// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Three dots that take turns
Row {
    property color color: Theme.accent

    spacing: 8

    Repeater {
        model: 3

        Rectangle {
            id: dot

            required property int index

            width: 9
            height: 9
            radius: 5
            color: parent.color
            opacity: 0.25

            SequentialAnimation on opacity {
                running: dot.visible
                loops: Animation.Infinite

                PauseAnimation { duration: dot.index * 160 }
                NumberAnimation { to: 1; duration: 280 }
                NumberAnimation { to: 0.25; duration: 280 }
                PauseAnimation { duration: (2 - dot.index) * 160 + 120 }
            }
        }
    }
}
