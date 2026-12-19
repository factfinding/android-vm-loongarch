// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A question with up to two answers besides "cancel"
Popup {
    id: p

    property string title
    property string text
    property string yes
    property string other
    property bool dangerous: false
    property var onYes
    property var onOther

    function ask(options) {
        title = options.title
        text = options.text || ""
        yes = options.yes
        other = options.other || ""
        dangerous = options.dangerous || false
        onYes = options.onYes
        onOther = options.onOther
        open()
    }

    anchors.centerIn: parent
    width: Math.min(420, parent ? parent.width - 40 : 420)
    modal: true
    padding: 24
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        radius: 14
        color: Theme.surface
        border.color: Theme.line
    }
    contentItem: ColumnLayout {
        spacing: 10

        Text {
            text: p.title
            color: Theme.text
            font.pixelSize: Theme.large
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Text {
            visible: text !== ""
            text: p.text
            textFormat: Text.PlainText
            color: Theme.faint
            font.pixelSize: Theme.normal
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.topMargin: 10
            Layout.alignment: Qt.AlignRight
            spacing: 8

            AppButton {
                text: "取消"
                onClicked: p.close()
            }
            AppButton {
                visible: p.other !== ""
                text: p.other
                onClicked: {
                    p.close()
                    p.onOther()
                }
            }
            AppButton {
                objectName: "confirmYes"
                text: p.yes
                primary: !p.dangerous
                danger: p.dangerous
                onClicked: {
                    p.close()
                    p.onYes()
                }
            }
        }
    }
}
