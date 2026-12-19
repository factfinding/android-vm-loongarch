// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick

QtObject {
    property bool dark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark

    readonly property color background: dark ? "#14171a" : "#f3f5f6"
    readonly property color sidebar: dark ? "#1a1e22" : "#e9edee"
    readonly property color surface: dark ? "#1f2429" : "#ffffff"
    readonly property color raised: dark ? "#2a3037" : "#eef1f2"
    readonly property color line: dark ? "#2e353c" : "#dde2e4"
    readonly property color text: dark ? "#e7eaec" : "#1a2024"
    readonly property color faint: dark ? "#98a2aa" : "#647078"
    readonly property color accent: dark ? "#35b58c" : "#0d8463"
    readonly property color accentText: dark ? "#08211a" : "#ffffff"
    readonly property color accentSoft: dark ? "#1d3a31" : "#dcf0ea"
    readonly property color warning: dark ? "#e0a843" : "#a86a00"
    readonly property color error: dark ? "#f0776c" : "#c0362c"

    // Over Android's picture, light or dark
    readonly property color bar: "#1a1e22"
    readonly property color barText: "#d8dde0"

    readonly property int radius: 10
    readonly property int small: 12
    readonly property int normal: 14
    readonly property int large: 18
    readonly property int huge: 26
}
