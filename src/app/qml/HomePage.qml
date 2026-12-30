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

        // A new version of the program
        Card {
            visible: Backend.updateState !== Backend.UpdateIdle && !(Backend.updateState === Backend.UpdateFailed && !Backend.autoUpdate)

            RowLayout {
                spacing: 12

                Icon {
                    name: Backend.updateState === Backend.UpdateFailed ? "warning" : "down"
                    color: Backend.updateState === Backend.UpdateFailed ? Theme.warning : Theme.accent
                    Layout.alignment: Qt.AlignTop
                }
                ColumnLayout {
                    spacing: 6
                    Layout.fillWidth: true

                    Text {
                        text: [
                            "",
                            "正在下载新版本 %1".arg(Backend.updateVersion),
                            "新版本 %1 已经下载好".arg(Backend.updateVersion),
                            "有新版本 %1".arg(Backend.updateVersion),
                            "新版本 %1 没有下载成功".arg(Backend.updateVersion)
                        ][Backend.updateState]
                        color: Theme.text
                        font.pixelSize: Theme.large
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: Backend.updateState === Backend.UpdateDownloading ? "下载好后重启程序就能用上，安卓里的数据不变"
                            : Backend.updateState === Backend.UpdateReady ? (Backend.active ? "关闭安卓后重启程序就能用上；也可以等下次打开程序" : "重启程序就能用上，安卓里的数据不变")
                            : Backend.updateState === Backend.UpdateManual ? "程序所在的文件夹不能修改，请到发布页下载新版本，解压后替换旧的"
                            : Backend.updateError + "。下次打开程序时会再试"
                        color: Theme.faint
                        font.pixelSize: Theme.normal
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    Progress {
                        visible: Backend.updateState === Backend.UpdateDownloading
                        value: Backend.updateProgress
                        Layout.fillWidth: true
                    }
                }
                AppButton {
                    visible: Backend.updateState === Backend.UpdateReady
                    enabled: !Backend.active
                    primary: true
                    text: "重启程序"
                    iconName: "restart"
                    onClicked: Backend.restartForUpdate()
                }
                AppButton {
                    visible: Backend.updateState === Backend.UpdateManual
                    text: "打开发布页"
                    onClicked: Qt.openUrlExternally(Backend.releasesUrl)
                }
            }
        }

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
