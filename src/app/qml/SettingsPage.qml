// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: page

    signal askRestart()

    readonly property var s: Backend.settings

    function upTo(list, limit) { return list.filter(v => v <= limit) }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            visible: Backend.restartNeeded
            Layout.fillWidth: true
            implicitHeight: 52
            color: Theme.accentSoft

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: 24

                Text {
                    text: "新设置在安卓下次启动时生效"
                    color: Theme.text
                    font.pixelSize: Theme.normal
                    Layout.fillWidth: true
                }
                AppButton {
                    text: "现在重启"
                    enabled: Backend.phase === Backend.On
                    onClicked: page.askRestart()
                }
            }
        }
        Flickable {
            id: flick

            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: column.implicitHeight + 48
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                id: column

                x: 24
                y: 24
                width: flick.width - 48
                spacing: 16

                Card {
                    title: "性能"

                    SettingRow {
                        title: "处理器"
                        detail: "这台电脑有 " + Backend.hostCpus + " 个核心"
                        Choice {
                            objectName: "cpus"
                            options: page.upTo([1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 64], Backend.hostCpus).map(v => ({ text: v + " 核", value: v }))
                            value: page.s.cpus
                            otherText: page.s.cpus + " 核"
                            onChosen: v => Backend.set("cpus", v)
                        }
                    }
                    SettingRow {
                        title: "内存"
                        detail: "这台电脑有 " + Math.round(Backend.hostMemoryMb / 1024) + " GB，给安卓的最好不超过一半"
                        Choice {
                            options: page.upTo([2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64], Backend.hostMemoryMb / 1024).map(v => ({ text: v + " GB", value: v * 1024 }))
                            value: page.s.memoryMb
                            otherText: Number((page.s.memoryMb / 1024).toFixed(1)) + " GB"
                            onChosen: v => Backend.set("memoryMb", v)
                        }
                    }
                    SettingRow {
                        title: "显卡"
                        detail: "自动会选最快的方式。画面不正常时再换"
                        Choice {
                            options: [
                                { text: "自动", value: "auto" },
                                { text: "直通驱动（AMD）", value: "native" },
                                { text: "转发", value: "venus" },
                                { text: "转发，没有 Vulkan", value: "virgl" },
                                { text: "不用显卡（慢）", value: "2d" }
                            ]
                            value: page.s.gpu
                            onChosen: v => Backend.set("gpu", v)
                        }
                    }
                }
                Card {
                    title: "屏幕和声音"

                    SettingRow {
                        title: "分辨率"
                        Choice {
                            objectName: "resolution"
                            options: [[1280, 720], [1600, 900], [1920, 1080], [2560, 1440], [3840, 2160], [720, 1280], [1080, 1920]].map(v => ({
                                text: v[0] + " × " + v[1] + (v[0] < v[1] ? "（竖屏）" : ""),
                                value: v[0] + "x" + v[1]
                            }))
                            value: page.s.width + "x" + page.s.height
                            onChosen: v => {
                                const size = v.split("x")
                                Backend.set("width", Number(size[0]))
                                Backend.set("height", Number(size[1]))
                            }
                        }
                    }
                    SettingRow {
                        title: "文字和图标大小"
                        Choice {
                            options: [
                                { text: "小", value: 160 },
                                { text: "中", value: 240 },
                                { text: "大", value: 320 },
                                { text: "特大", value: 480 }
                            ]
                            value: page.s.dpi
                            otherText: page.s.dpi + " dpi"
                            onChosen: v => Backend.set("dpi", v)
                        }
                    }
                    SettingRow {
                        title: "声音"
                        Toggle {
                            value: page.s.sound
                            onChosen: v => Backend.set("sound", v)
                        }
                    }
                    SettingRow {
                        title: "麦克风"
                        detail: "打开后，安卓里的应用可以录音"
                        Toggle {
                            enabled: page.s.sound
                            value: page.s.microphone
                            onChosen: v => Backend.set("microphone", v)
                        }
                    }
                    SettingRow {
                        title: "共用剪贴板"
                        detail: "在电脑上复制的文字可以在安卓里粘贴，反过来也可以"
                        Toggle {
                            value: page.s.clipboard
                            onChosen: v => Backend.set("clipboard", v)
                        }
                    }
                }
                Card {
                    title: "机型"

                    SettingRow {
                        title: "厂商"
                        detail: "应用看到的手机。留空就用安卓镜像自带的"
                        Field {
                            placeholderText: "默认"
                            value: page.s.manufacturer
                            onChosen: v => Backend.set("manufacturer", v)
                        }
                    }
                    SettingRow {
                        title: "品牌"
                        Field {
                            placeholderText: "默认"
                            value: page.s.brand
                            onChosen: v => Backend.set("brand", v)
                        }
                    }
                    SettingRow {
                        title: "型号"
                        Field {
                            placeholderText: "默认"
                            value: page.s.model
                            onChosen: v => Backend.set("model", v)
                        }
                    }
                    SettingRow {
                        title: "显卡名称"
                        detail: "有些游戏只对手机显卡开放高画质或 Vulkan"
                        Choice {
                            options: [
                                { text: "真实的", value: "" },
                                { text: "Mali-G710", value: "mali-g710" },
                                { text: "Mali-G77", value: "mali-g77" },
                                { text: "Adreno 750", value: "adreno-750" }
                            ]
                            value: page.s.gpuIdentity
                            onChosen: v => Backend.set("gpuIdentity", v)
                        }
                    }
                }
                Card {
                    title: "手机应用翻译"

                    SettingRow {
                        title: "忽略极小数归零（FZ）"
                        detail: "这三项都能让浮点运算更快，结果和手机处理器有极小的差别。应用计算出错时可以关掉试试"
                        Toggle {
                            value: page.s.ignoreFz
                            onChosen: v => Backend.set("ignoreFz", v)
                        }
                    }
                    SettingRow {
                        title: "快速处理无效数（NaN）"
                        Toggle {
                            value: page.s.fastNan
                            onChosen: v => Backend.set("fastNan", v)
                        }
                    }
                    SettingRow {
                        title: "快速估算倒数"
                        Toggle {
                            value: page.s.fastEstimate
                            onChosen: v => Backend.set("fastEstimate", v)
                        }
                    }
                }
                Card {
                    title: "更新"

                    SettingRow {
                        title: "自动下载更新"
                        detail: "程序 " + Backend.appVersion + "。打开程序时检查新版本，在后台下载：新程序在重启程序后生效，新的安卓在下次启动安卓时生效"
                        Toggle {
                            value: Backend.autoUpdate
                            onChosen: v => Backend.autoUpdate = v
                        }
                    }
                }
                Card {
                    title: "高级"

                    SettingRow {
                        title: "ADB 调试"
                        detail: page.s.adb ? "地址是 127.0.0.1:" + page.s.adbPort + "。第一次连接时，要在安卓里点允许" : "给开发者用，平时不要打开"
                        Toggle {
                            value: page.s.adb
                            onChosen: v => Backend.set("adb", v)
                        }
                    }
                    SettingRow {
                        title: "安卓镜像"
                        detail: Backend.installing ? Backend.installText : "版本 " + Backend.imageVersion
                        AppButton {
                            visible: Backend.canDownload && !Backend.installing
                            enabled: !Backend.active
                            text: "检查更新"
                            onClicked: Backend.download()
                        }
                        AppButton {
                            visible: !Backend.installing
                            enabled: !Backend.active
                            text: "从文件夹安装"
                            onClicked: images.open()
                        }
                        AppButton {
                            visible: Backend.installing
                            text: "取消"
                            onClicked: Backend.cancelInstall()
                        }
                    }
                    Progress {
                        visible: Backend.installing
                        value: Backend.installProgress
                    }
                    SettingRow {
                        title: "数据位置"
                        detail: Backend.dataDirectory
                        AppButton {
                            text: "打开"
                            iconName: "folder"
                            onClicked: Backend.openDirectory(Backend.dataDirectory)
                        }
                    }
                }
            }
        }
    }
    FolderDialog {
        id: images

        title: "选择有 system.img 和 vendor.img 的文件夹"
        onAccepted: Backend.installDirectory(selectedFolder)
    }
}
