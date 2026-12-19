// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// The first start: look at the computer, get Android
Flickable {
    id: page

    contentHeight: column.implicitHeight + 80
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: column

        y: 40
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(620, page.width - 48)
        spacing: 16

        Text {
            text: "准备" + Backend.appName
            color: Theme.text
            font.pixelSize: Theme.huge
            font.weight: Font.DemiBold
        }
        Text {
            text: "只需要做一次。"
            color: Theme.faint
            font.pixelSize: Theme.normal
            Layout.bottomMargin: 8
        }
        Card {
            title: "1  检查这台电脑"

            Repeater {
                model: Backend.checks
                CheckRow {}
            }
            AppButton {
                visible: !Backend.canRun
                text: "重新检查"
                iconName: "restart"
                onClicked: Backend.recheck()
            }
        }
        Card {
            title: "2  安装安卓"
            enabled: Backend.canRun
            opacity: enabled ? 1 : 0.5

            Text {
                text: Backend.imageVersion !== "" ? "已安装版本 " + Backend.imageVersion
                    : Backend.installing ? Backend.installText
                    : Backend.canDownload ? "大约需要下载 1.7 GB，中断后可以接着下。"
                    : "选择一个文件夹，里面要有 vmlinux.efi、ramdisk.img、system.img 和 vendor.img。"
                color: Theme.faint
                font.pixelSize: Theme.normal
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Progress {
                visible: Backend.installing
                value: Backend.installProgress
            }
            RowLayout {
                visible: Backend.imageVersion === ""
                spacing: 8

                AppButton {
                    visible: Backend.canDownload && !Backend.installing
                    primary: true
                    text: "下载"
                    iconName: "install"
                    onClicked: Backend.download()
                }
                AppButton {
                    visible: !Backend.installing
                    primary: !Backend.canDownload
                    text: "从文件夹安装"
                    iconName: "folder"
                    onClicked: images.open()
                }
                AppButton {
                    visible: Backend.installing
                    text: "取消"
                    onClicked: Backend.cancelInstall()
                }
            }
        }
    }
    FolderDialog {
        id: images

        title: "选择安卓镜像所在的文件夹"
        onAccepted: Backend.installDirectory(selectedFolder)
    }
}
