// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: w

    property alias confirm: confirm

    function toast(text, error) { toast.show(text, error) }
    function bringUp() {
        if (visibility === Window.Minimized || !visible)
            show()
        raise()
        requestActivate()
    }

    color: Theme.background
    font.pixelSize: Theme.normal
    palette {
        window: Theme.background
        windowText: Theme.text
        base: Theme.surface
        text: Theme.text
        button: Theme.raised
        buttonText: Theme.text
        mid: Theme.faint
        highlight: Theme.accent
        highlightedText: Theme.accentText
        toolTipBase: Theme.surface
        toolTipText: Theme.text
    }

    Toast {
        id: toast

        parent: w.Overlay.overlay
    }
    Confirm {
        id: confirm

        parent: w.Overlay.overlay
    }
}
