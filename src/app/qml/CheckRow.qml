// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Layouts

// One result of looking at the computer
RowLayout {
    id: row

    required property var modelData

    spacing: 12
    Layout.fillWidth: true

    Icon {
        name: ["check", "warning", "error"][row.modelData.level]
        color: [Theme.accent, Theme.warning, Theme.error][row.modelData.level]
        Layout.alignment: Qt.AlignTop
    }
    Text {
        text: row.modelData.title
        color: Theme.text
        font.pixelSize: Theme.normal
        Layout.preferredWidth: 60
        Layout.alignment: Qt.AlignTop
    }
    Text {
        text: row.modelData.detail
        textFormat: Text.PlainText
        color: row.modelData.level === 2 ? Theme.error : Theme.faint
        font.pixelSize: Theme.normal
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
    }
    AppButton {
        visible: row.modelData.fixable
        text: "授权"
        onClicked: Backend.grantKvm()
    }
}
