// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

AppWindow {
    id: w

    // The computer or the Android image is not ready.
    readonly property bool setup: !Backend.active && (!Backend.canRun || Backend.imageVersion === "")
    property int page: 0

    signal openAndroid()

    title: Backend.appName
    width: 940
    height: 640
    minimumWidth: 720
    minimumHeight: 480
    visible: true

    Loader {
        anchors.fill: parent
        active: w.setup
        sourceComponent: SetupPage {}
    }

    Loader {
        anchors.fill: parent
        active: !w.setup
        sourceComponent: pages
    }

    Component {
        id: pages

        RowLayout {
            spacing: 0

            Rectangle {
                Layout.fillHeight: true
                implicitWidth: 176
                color: Theme.sidebar

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 4

                    Text {
                        text: Backend.appName
                        color: Theme.text
                        font.pixelSize: Theme.large
                        font.weight: Font.DemiBold
                        Layout.margins: 10
                        Layout.bottomMargin: 14
                    }
                    Repeater {
                        model: [
                            { text: "首页", icon: "home" },
                            { text: "应用", icon: "apps" },
                            { text: "翻译", icon: "chip" },
                            { text: "设置", icon: "settings" }
                        ]

                        AbstractButton {
                            id: nav

                            required property var modelData
                            required property int index
                            readonly property bool current: w.page === index

                            objectName: "nav" + index
                            Layout.fillWidth: true
                            implicitHeight: 40
                            text: modelData.text
                            onClicked: w.page = index

                            contentItem: Row {
                                leftPadding: 10
                                spacing: 12

                                Icon {
                                    name: nav.modelData.icon
                                    color: nav.current ? Theme.accent : Theme.faint
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: nav.text
                                    color: nav.current ? Theme.text : Theme.faint
                                    font.pixelSize: Theme.normal
                                    font.weight: nav.current ? Font.DemiBold : Font.Normal
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            background: Rectangle {
                                radius: 8
                                color: nav.current ? Theme.surface : Theme.text
                                opacity: nav.current ? 1 : nav.hovered ? 0.06 : 0
                                border.width: nav.visualFocus ? 2 : 0
                                border.color: Theme.accent
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }

                    // What is being sent to Android
                    ColumnLayout {
                        visible: Backend.transferText !== ""
                        Layout.margins: 10
                        spacing: 8

                        Text {
                            text: Backend.transferText
                            textFormat: Text.PlainText
                            color: Theme.faint
                            font.pixelSize: Theme.small
                            wrapMode: Text.WrapAnywhere
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Progress { value: Backend.transferProgress }
                    }
                    Text {
                        text: Backend.appVersion
                        color: Theme.faint
                        font.pixelSize: Theme.small
                        Layout.leftMargin: 10
                    }
                }
            }
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: w.page

                HomePage {
                    onOpenAndroid: w.openAndroid()
                    onOpenApps: w.page = 1
                    onOpenSettings: w.page = 3
                }
                AppsPage {
                    onAskUninstall: (packageName, label) => w.confirm.ask({
                        title: "卸载“" + label + "”？",
                        text: "它在安卓里的数据也会删除。",
                        yes: "卸载",
                        dangerous: true,
                        onYes: () => Backend.uninstall(packageName)
                    })
                }
                TranslationPage {
                    shown: w.page === 2
                    onAskClear: (title, text, yes, action) => w.confirm.ask({
                        title: title,
                        text: text,
                        yes: yes,
                        dangerous: true,
                        onYes: action
                    })
                }
                SettingsPage {
                    onAskRestart: w.confirm.ask({
                        title: "重启安卓？",
                        text: "正在运行的应用会关闭，新设置随后生效。",
                        yes: "重启",
                        onYes: () => Backend.restart()
                    })
                }
            }
        }
    }
}
