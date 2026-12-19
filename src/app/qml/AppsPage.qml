// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: page

    signal askUninstall(string packageName, string label)

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 16

        RowLayout {
            spacing: 12

            Field {
                id: search

                Layout.preferredWidth: 260
                leftPadding: 36
                placeholderText: "搜索应用"

                Icon {
                    x: 10
                    y: 9
                    size: 18
                    name: "search"
                    color: Theme.faint
                }
            }
            Item { Layout.fillWidth: true }
            AppButton {
                text: "安装 APK"
                iconName: "install"
                onClicked: dialog.open()
            }
        }
        GridView {
            id: grid

            readonly property int columns: Math.max(1, Math.floor(width / 108))
            readonly property string filter: search.text.trim().toLowerCase()

            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: count > 0
            clip: true
            cellWidth: Math.floor(width / columns)
            cellHeight: 108
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            model: AppsFilter {
                sourceModel: Backend.apps
                text: search.text
            }
            delegate: AppCell {
                width: grid.cellWidth
                height: grid.cellHeight
                onMenu: {
                    menu.packageName = packageName
                    menu.label = label
                    menu.system = system
                    menu.popup()
                }
            }
        }
        Text {
            visible: grid.count === 0
            text: search.text !== "" ? "没有找到" : "安卓第一次启动后，应用会出现在这里"
            color: Theme.faint
            font.pixelSize: Theme.normal
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
        Text {
            text: "APK 和其他文件也可以直接拖进来"
            color: Theme.faint
            font.pixelSize: Theme.small
        }
    }
    Menu {
        id: menu

        property string packageName
        property string label
        property bool system

        MenuItem {
            text: "打开"
            onTriggered: Backend.launch(menu.packageName)
        }
        MenuItem {
            text: "卸载"
            enabled: !menu.system && Backend.phase === Backend.On
            onTriggered: page.askUninstall(menu.packageName, menu.label)
        }
    }
    FileDialog {
        id: dialog

        fileMode: FileDialog.OpenFiles
        nameFilters: ["安卓安装包 (*.apk)"]
        onAccepted: Backend.sendFiles(selectedFiles)
    }
    DropArea {
        anchors.fill: parent
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => Backend.sendFiles(drop.urls)

        Rectangle {
            anchors.fill: parent
            anchors.margins: 12
            visible: parent.containsDrag
            radius: 14
            color: Theme.accentSoft
            opacity: 0.92
            border.width: 2
            border.color: Theme.accent

            Text {
                anchors.centerIn: parent
                text: "松开后发给安卓，APK 会直接安装"
                color: Theme.accent
                font.pixelSize: Theme.large
            }
        }
    }
}
