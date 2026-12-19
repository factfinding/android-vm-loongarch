// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: page

    signal openAndroid()
    signal openApps()
    signal openSettings()

    readonly property var problems: Backend.checks.filter(c => c.level > 0)
    readonly property var s: Backend.settings

    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: column

        x: 24
        y: 24
        width: page.width - 48
        spacing: 16

        Card {
            RowLayout {
                Layout.topMargin: 8
                Layout.bottomMargin: 8
                spacing: 20

                Rectangle {
                    implicitWidth: 64
                    implicitHeight: 64
                    radius: 18
                    color: Backend.active ? Theme.accent : Theme.raised

                    Icon {
                        anchors.centerIn: parent
                        name: "phone"
                        size: 34
                        color: Backend.active ? Theme.accentText : Theme.faint
                    }
                }
                ColumnLayout {
                    spacing: 6

                    RowLayout {
                        spacing: 14

                        Text {
                            objectName: "status"
                            text: ["安卓已关机", "正在启动虚拟机", "安卓正在启动", "安卓正在运行", "安卓正在关机"][Backend.phase]
                            color: Theme.text
                            font.pixelSize: Theme.huge
                            font.weight: Font.DemiBold
                        }
                        Busy { visible: Backend.active && Backend.phase !== Backend.On }
                    }
                    Text {
                        text: "%1 核 · %2 GB 内存 · %3×%4".arg(page.s.cpus).arg(Number((page.s.memoryMb / 1024).toFixed(1))).arg(page.s.width).arg(page.s.height)
                        color: Theme.faint
                        font.pixelSize: Theme.normal
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 8

                AppButton {
                    objectName: "start"
                    primary: true
                    text: Backend.active ? "打开窗口" : "启动"
                    iconName: Backend.active ? "phone" : "play"
                    onClicked: {
                        Backend.start()
                        page.openAndroid()
                    }
                }
                AppButton {
                    objectName: "stop"
                    visible: Backend.active
                    enabled: Backend.phase !== Backend.Stopping
                    text: "关机"
                    iconName: "power"
                    onClicked: Backend.phase === Backend.Starting ? Backend.kill() : Backend.stop()
                }
                AppButton {
                    visible: Backend.phase === Backend.On
                    text: "重启"
                    iconName: "restart"
                    onClicked: Backend.reboot()
                }
            }
        }

        Card {
            visible: page.problems.length > 0
            title: "这台电脑"

            Repeater {
                model: page.problems
                CheckRow {}
            }
        }

        Card {
            visible: Backend.apps.count > 0
            title: "最近使用"

            GridView {
                id: grid

                readonly property int columns: Math.max(1, Math.floor(width / 96))

                Layout.fillWidth: true
                implicitHeight: Math.min(2, Math.ceil(count / columns)) * cellHeight
                cellWidth: width / columns
                cellHeight: 104
                interactive: false
                clip: true
                model: Backend.apps
                delegate: AppCell {
                    width: grid.cellWidth
                    height: grid.cellHeight
                }
            }
            AppButton {
                text: "全部应用"
                onClicked: page.openApps()
            }
        }
    }
}
