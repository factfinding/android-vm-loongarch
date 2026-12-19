// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Image {
    property string name
    property color color: Theme.text
    property int size: 20

    width: size
    height: size
    sourceSize: Qt.size(size * Screen.devicePixelRatio, size * Screen.devicePixelRatio)
    source: name ? "image://icon/" + name + "/" + color.toString().slice(1) : ""
}
