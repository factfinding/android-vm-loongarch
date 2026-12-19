// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Window

// Two windows: the program's own, and Android
QtObject {
    id: main

    // The last window closes while Android runs: what shall become of it?
    function askToLeave(window) {
        window.confirm.ask({
            title: "安卓还在运行",
            text: "留在后台时它继续占用内存，再次打开本程序可以接着用。",
            yes: "关机并退出",
            other: "留在后台",
            onYes: () => {
                main.leaving = true
                Backend.stop()
            },
            onOther: () => Qt.quit()
        })
    }

    property bool leaving: false

    property HomeWindow home: HomeWindow {
        onClosing: close => {
            if (Backend.active && !main.android.visible) {
                close.accepted = false
                main.askToLeave(main.home)
            }
        }
        onOpenAndroid: main.android.bringUp()
    }

    property AndroidWindow android: AndroidWindow {
        onClosing: close => {
            if (Backend.active && !main.home.visible) {
                close.accepted = false
                main.askToLeave(main.android)
            }
        }
        onOpenHome: main.home.bringUp()
    }

    property Connections events: Connections {
        target: Backend

        function onMessage(text, error) {
            const w = main.android.active || !main.home.visible ? main.android : main.home
            w.toast(text, error)
        }
        function onStopRefused(reason) {
            main.leaving = false
            const w = main.android.active || !main.home.visible ? main.android : main.home
            w.confirm.ask({
                title: "安卓没有关机",
                text: reason + "。强制关机和拔电源一样，刚保存的内容可能丢失。",
                yes: "强制关机",
                dangerous: true,
                onYes: () => Backend.kill()
            })
        }
        function onPhaseChanged() {
            if (main.leaving && Backend.phase === Backend.Off)
                Qt.quit()
        }
        function onShowAndroid() { main.android.bringUp() }
        function onShowHome() { main.home.bringUp() }
    }
}
