// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The translator of ARM apps: its compilation ahead of time, the caches and the settings of each app
Item {
    id: page

    // The page is in front: the state is asked for every few seconds.
    property bool shown
    property string opened  // the app whose details are open

    signal askClear(string title, string text, string yes, var action)

    readonly property var t: Backend.translation
    readonly property var st: t.state
    readonly property bool on: Backend.phase === Backend.On
    readonly property bool ready: on && t.loaded && !t.unsupported
    readonly property var fpChoices: [
        { text: "跟随全局设置", value: "" },
        { text: "开", value: "1" },
        { text: "关", value: "0" }
    ]

    function size(bytes) {
        if (bytes >= 1024 * 1024 * 1024) return (bytes / (1024 * 1024 * 1024)).toFixed(1) + " GB"
        const mb = bytes / (1024 * 1024)
        return (mb < 10 ? mb.toFixed(1) : mb.toFixed(0)) + " MB"
    }
    function stateText() {
        if (st.paused) return "已暂停"
        if (st.running && st.running.length > 0) return "正在编译：" + st.running.map(r => r.text).join("，")
        if (st.queued > 0) return "还有 " + st.queued + " 个等着编译"
        return "没有要编译的"
    }
    function appText(a) {
        let parts = []
        if (a.compiling) parts.push("正在编译")
        else if (a.published > 0) parts.push("已提前编译 " + a.published + "/" + a.jobs + "，" + size(a.aotBytes))
        else if (a.queued > 0) parts.push("等着编译")
        else if (a.jobs > 0) parts.push("还没有编译")
        if (a.failed > 0) parts.push(a.failed + " 个没编译成")
        if (a.cacheBytes >= 0) parts.push("缓存 " + size(a.cacheBytes))
        if (a.fz !== "" || a.nan !== "" || a.estimate !== "") parts.push("有单独的浮点设置")
        return parts.length > 0 ? parts.join(" · ") : "还没有运行过手机代码"
    }

    Timer {
        interval: 3000
        repeat: true
        triggeredOnStart: true
        running: page.shown && page.on
        onTriggered: page.t.refresh()
    }

    Flickable {
        id: flick

        anchors.fill: parent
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
                visible: !page.ready

                Text {
                    text: !page.on ? "安卓启动以后，这里可以查看和管理提前编译的代码。下面每个应用的浮点设置随时可以改。"
                        : page.t.unsupported ? "这个版本的安卓镜像还不能在这里管理翻译，更新安卓镜像以后就可以。"
                        : "正在问安卓……"
                    color: Theme.faint
                    font.pixelSize: Theme.normal
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
            Card {
                visible: page.ready
                title: "提前编译"

                Text {
                    text: "安卓在后台把应用里的手机代码提前翻译好，应用打开和运行都会快一些。编译用的是电脑空闲的时间。"
                    color: Theme.faint
                    font.pixelSize: Theme.small
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    visible: page.t.error !== ""
                    text: "翻译服务没有回答：" + page.t.error
                    color: Theme.error
                    font.pixelSize: Theme.small
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                SettingRow {
                    title: "状态"
                    detail: page.stateText()

                    AppButton {
                        objectName: "aotPause"
                        enabled: !page.t.busy && page.t.error === ""
                        text: page.st.paused ? "继续" : "暂停"
                        onClicked: page.t.command([page.st.paused ? "resume" : "pause"])
                    }
                }
                SettingRow {
                    title: "编译哪些应用"
                    detail: page.st.mode === "selected" ? "只编译在下面选了“编译”的应用" : "所有应用，在下面选了“不编译”的除外"

                    Choice {
                        objectName: "aotMode"
                        enabled: !page.t.busy && page.t.error === ""
                        options: [{ text: "全部应用", value: "all" }, { text: "只编译选中的", value: "selected" }]
                        value: page.st.mode
                        onChosen: v => page.t.command(["mode", v])
                    }
                }
                SettingRow {
                    title: "同时编译几个"
                    detail: "多几个更快编译完，但更占处理器"

                    Choice {
                        enabled: !page.t.busy && page.t.error === ""
                        options: Array.from({ length: page.st.maxWorkers || 4 }, (_, i) => ({ text: (i + 1) + " 个", value: i + 1 }))
                        value: page.st.workers
                        onChosen: v => page.t.command(["workers", String(v)])
                    }
                }
                SettingRow {
                    title: "系统库"
                    detail: {
                        const s = page.st.system || {}
                        return "所有手机应用都要用的库。" + (s.jobs > 0 ? "已编译 " + s.published + "/" + s.jobs + "，" + page.size(s.bytes) : "还没有用到")
                    }

                    Toggle {
                        enabled: !page.t.busy && page.t.error === ""
                        value: page.st.system ? page.st.system.on : true
                        onChosen: v => page.t.command(["system", v ? "on" : "off"])
                    }
                    AppButton {
                        enabled: !page.t.busy && page.t.error === ""
                        text: "重新编译"
                        onClicked: page.t.command(["rebuild", "system"])
                    }
                    AppButton {
                        enabled: !page.t.busy && page.t.error === ""
                        text: "清空"
                        onClicked: page.askClear("清空系统库提前编译的代码？", "以后会重新编译。在那之前，手机应用会慢一些。", "清空",
                                                 () => page.t.command(["clear", "system"]))
                    }
                }
                SettingRow {
                    title: "占用空间"
                    detail: "提前编译的代码一共 " + page.size(page.st.storeBytes || 0) + "，安卓里还剩 " + page.size(page.st.freeBytes || 0)
                }
            }
            Card {
                visible: page.ready
                title: "Java 代码（ART）"

                SettingRow {
                    title: "编译应用的 Java 代码"
                    detail: {
                        const s = page.t.artState
                        if (s === "start" || s === "running") return "正在后台编译，可能要几分钟到几十分钟"
                        return (s === "done" ? "刚才的编译已经完成。" : "")
                            + "安卓平时在屏幕熄灭半小时后才编译，按照应用常用的部分编译，编译完应用更流畅。也可以现在就编译"
                    }

                    AppButton {
                        objectName: "artCompile"
                        enabled: !page.t.busy && page.t.artState !== "start" && page.t.artState !== "running"
                        text: "现在编译"
                        onClicked: page.t.compileApps()
                    }
                }
            }
            Card {
                title: "应用"

                Text {
                    text: "点一个应用，可以单独设置它。浮点设置在应用下次打开时生效，“跟随全局设置”用的是设置页里的三项。"
                    color: Theme.faint
                    font.pixelSize: Theme.small
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    visible: page.t.apps.count === 0
                    text: "还没有应用"
                    color: Theme.faint
                    font.pixelSize: Theme.normal
                }
                Repeater {
                    model: page.t.apps

                    ColumnLayout {
                        id: app

                        required property string packageName
                        required property string label
                        required property var iconSource
                        required property string policy
                        required property bool compile
                        required property int published
                        required property int jobs
                        required property int queued
                        required property int failed
                        required property real aotBytes
                        required property real cacheBytes
                        required property bool compiling
                        required property string fz
                        required property string nan
                        required property string estimate
                        readonly property bool open: page.opened === packageName

                        Layout.fillWidth: true
                        spacing: 8

                        AbstractButton {
                            id: head

                            objectName: "app_" + app.packageName
                            Layout.fillWidth: true
                            implicitHeight: 52
                            onClicked: page.opened = app.open ? "" : app.packageName

                            contentItem: RowLayout {
                                spacing: 12

                                AppIcon {
                                    implicitWidth: 36
                                    implicitHeight: 36
                                    source: app.iconSource
                                    label: app.label
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: app.label
                                        textFormat: Text.PlainText
                                        color: Theme.text
                                        font.pixelSize: Theme.normal
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: page.appText(app)
                                        color: app.compiling ? Theme.accent : Theme.faint
                                        font.pixelSize: Theme.small
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }
                                Icon {
                                    name: "down"
                                    size: 16
                                    color: Theme.faint
                                    rotation: app.open ? 180 : 0
                                }
                            }
                            background: Rectangle {
                                radius: 8
                                color: Theme.text
                                opacity: head.hovered ? 0.05 : 0
                                border.width: head.visualFocus ? 2 : 0
                                border.color: Theme.accent
                            }
                        }
                        ColumnLayout {
                            visible: app.open
                            Layout.fillWidth: true
                            Layout.leftMargin: 48
                            Layout.bottomMargin: 8
                            spacing: 8

                            SettingRow {
                                title: "提前编译"
                                detail: app.policy === "default" ? (app.compile ? "按上面的设置：编译" : "按上面的设置：不编译") : ""

                                Choice {
                                    enabled: page.ready && !page.t.busy
                                    options: [
                                        { text: "按上面的设置", value: "default" },
                                        { text: "编译", value: "on" },
                                        { text: "不编译", value: "off" }
                                    ]
                                    value: app.policy
                                    onChosen: v => page.t.command(["app", app.packageName, v])
                                }
                            }
                            SettingRow {
                                title: "忽略极小数归零（FZ）"
                                Choice {
                                    options: page.fpChoices
                                    value: app.fz
                                    onChosen: v => page.t.setOption(app.packageName, "fz", v)
                                }
                            }
                            SettingRow {
                                title: "快速处理无效数（NaN）"
                                Choice {
                                    options: page.fpChoices
                                    value: app.nan
                                    onChosen: v => page.t.setOption(app.packageName, "nan", v)
                                }
                            }
                            SettingRow {
                                title: "快速估算倒数"
                                Choice {
                                    options: page.fpChoices
                                    value: app.estimate
                                    onChosen: v => page.t.setOption(app.packageName, "estimate", v)
                                }
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8

                                AppButton {
                                    enabled: page.ready && !page.t.busy && app.jobs > 0
                                    text: "重新编译"
                                    onClicked: page.t.command(["rebuild", app.packageName])
                                }
                                AppButton {
                                    enabled: page.ready && !page.t.busy && app.jobs > 0
                                    text: "清空提前编译的代码"
                                    onClicked: page.askClear("清空“" + app.label + "”提前编译的代码？",
                                                             "它运行过的代码记录也会清掉，以后重新编译。", "清空",
                                                             () => page.t.command(["clear", app.packageName, "aot"]))
                                }
                                AppButton {
                                    enabled: page.ready && !page.t.busy
                                    text: "清空缓存"
                                    onClicked: page.askClear("清空“" + app.label + "”的缓存？",
                                                             "应用会先关闭。缓存里有翻译器边运行边翻译的代码（JIT），应用自己的临时文件也会删掉，账号和数据不会删。下次打开会慢一些。",
                                                             "清空", () => page.t.clearCache(app.packageName))
                                }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: Theme.line
                        }
                    }
                }
            }
        }
    }
}
