// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

// A list to choose one value from: options is [{text, value}]
ComboBox {
    id: c

    property var options: []
    property var value
    // The value is not one of the options.
    property string otherText: String(value)

    signal chosen(var value)

    function sync() {
        const known = options.some(o => o.value === value)
        model = known ? options : options.concat([{ text: otherText, value: value }])
        currentIndex = model.findIndex(o => o.value === value)
    }

    textRole: "text"
    implicitWidth: 210
    implicitHeight: 36
    leftPadding: 12
    font.pixelSize: Theme.normal
    onValueChanged: sync()
    onOptionsChanged: sync()
    Component.onCompleted: sync()
    onActivated: i => {
        const v = model[i].value
        sync()  // shows the new value when it has been taken
        chosen(v)
    }

    contentItem: Text {
        text: c.displayText
        font: c.font
        color: Theme.text
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Icon {
        x: c.width - width - 10
        y: (c.height - height) / 2
        name: "down"
        size: 16
        color: Theme.faint
    }
    background: Rectangle {
        radius: 8
        color: Theme.raised
        border.width: c.visualFocus ? 2 : 0
        border.color: Theme.accent
    }
    delegate: ItemDelegate {
        required property var modelData
        required property int index

        width: ListView.view.width
        height: 34
        highlighted: c.highlightedIndex === index
        contentItem: Text {
            text: modelData.text
            font.pixelSize: Theme.normal
            font.weight: c.currentIndex === index ? Font.DemiBold : Font.Normal
            color: c.currentIndex === index ? Theme.accent : Theme.text
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 6
            color: parent.highlighted ? Theme.raised : "transparent"
        }
    }
    popup: Popup {
        y: c.height + 4
        width: c.width
        height: Math.min(contentItem.implicitHeight + 12, 320)
        padding: 6
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: c.popup.visible ? c.delegateModel : null
            currentIndex: c.highlightedIndex
            ScrollBar.vertical: ScrollBar {}
        }
        background: Rectangle {
            radius: Theme.radius
            color: Theme.surface
            border.color: Theme.line
        }
    }
}
