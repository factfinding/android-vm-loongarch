# 程序和安卓里的服务之间的协议

通道是一个 virtio 串口，名字是 `avm.agent`，主机一侧是 `$XDG_RUNTIME_DIR/<id>/agent` 这个 Unix 套接字。
只有能打开这个套接字的用户能控制安卓。安卓里是 `/dev/vport<N>p1`，由系统应用 `AvmAgent` 打开
（源码在安卓源码树的 `device/waydroid/waydroid/vm_loongarch64/agent`）。

## 帧

`A5 5A`、类型（1 字节）、`0`、长度（4 字节，小端）、内容。类型 1 是 JSON，类型 2 是文件内容（流号 4 字节小端，后面是数据）。
内容最多 16 MiB。任何一端重启后，通道里可能留有半个旧帧，读的一方要跳到下一个合理的帧头。
安卓一侧如果等了 10 秒还没收完一帧，就认为发送的程序已经退出，丢掉它。

## 消息

- 请求：`{"id": 7, "method": "apps.list", "params": {...}}`
- 回答：`{"id": 7, "result": ...}` 或 `{"id": 7, "error": "说明"}`
- 事件（安卓发出，不用回答）：`{"event": "apps.changed", "params": {...}}`

安卓启动完成后服务发 `hello` 事件；程序连上时发一个 `id` 为 0 的 `hello` 请求，它可能在通道里等到服务启动。
两者内容一样：`{"protocol": 1, "session": "...", "android": "16", "build": "..."}`。服务每次启动有自己的 `session`，
收到新的就表示服务重新启动过，之前没有完成的请求全部作废。回答 `hello` 请求之后，服务再发一次 `rotation` 和 `foreground`。

| 方法 | 参数 | 结果 |
|---|---|---|
| `apps.list` | | `[{"package", "label", "version", "system"}]` |
| `apps.icon` | `package`, `size` | `{"png": "base64"}` |
| `apps.launch` | `package` | |
| `apps.uninstall` | `package` | |
| `apps.install` | `stream` | `{"package"}` |
| `file.begin` | `name`, `size` | `{"stream": 3}`；之后发类型 2 的帧 |
| `file.cancel` | `stream` | |
| `file.save` | `stream` | 存到“下载”目录 |
| `key` | `key`: `back`、`home`、`recents`、`volume_up`、`volume_down`、`power`、`wakeup`（只点亮屏幕） | |
| `rotate` | | 横竖屏切换 |
| `clipboard.set` | `text` | |
| `power` | `action`: `shutdown`、`reboot` | |
| `gamepad.add` | `pad`（程序给的编号）、`name`、`bus`、`vendor`、`product`、`version`、`keys`（按键的 Linux 编号）、`axes`（每个轴 `[编号, 当前值, 最小, 最大, fuzz, flat, resolution]`） | 安卓用 uinput 建一个同样的设备 |
| `gamepad.input` | `pad`、`events`：`[类型, 编号, 值, ...]`，只有 `EV_KEY` 和 `EV_ABS`，最后由安卓补上 `SYN_REPORT` | 不带 `id`，没有回答 |
| `gamepad.remove` | `pad` | |
| `translation.status` | `packages`：要知道缓存大小的应用 | `{"aot": berberis_aot ctl status 的 "aot", "aotError": 没有状态时的原因, "cache": {应用: 缓存字节数}, "dexopt": ART 编译的状态，"" 表示还没开始过，或 "start"、"running"、"done"}`；缓存是应用的 cache 和 code_cache，翻译器的 JIT 缓存在后者里 |
| `translation.control` | `words`：`berberis_aot ctl` 的参数，只接受 `status`、`mode all\|selected`、`pause`、`resume`、`workers 1-4`、`system on\|off`、`app 应用 on\|off\|default`、`rebuild 应用\|system`、`clear system`、`clear 应用 aot`（JIT 缓存要 root 才能删，见 `translation.clearCache`） | 它的 JSON 回答 |
| `translation.clearCache` | `package` | 先停止应用，再清空它的 cache 和 code_cache |
| `translation.dexopt` | | 让 ART 现在编译应用的 Java 代码（`cmd package art dexopt-packages -r bg-dexopt`，和熄屏空闲时安卓自己做的一样）；已经在编译时什么也不做 |
| `translation.properties` | `properties`：`{"berberis.fz_ignore.应用": "1"}` 这样的，名字是 `fz_ignore`、`fast_nan`、`fast_estimate` 加小写的应用名，值是 `""`（跟随全局）、`"0"` 或 `"1"` | 安卓结束后就忘了，程序每次连上时再发 |

| 事件 | 参数 |
|---|---|
| `hello` | 见上 |
| `file.ack` | `stream`, `received`：程序最多比它多发 1 MiB |
| `clipboard` | `text` |
| `apps.changed` | |
| `foreground` | `package`, `label`；在桌面时 `label` 是空的 |
| `rotation` | `rotation`：安卓画的内容在画面里顺时针转了几个 90 度，程序把它转回来 |
| `screen` | `on`：屏幕亮了还是熄了；`hello` 里的 `screenOn` 是开始时的样子 |

密码管理器之类标成敏感的剪贴板内容不发给主机。不认识的方法回答错误，所以新的程序可以用旧的镜像。
没有 `id` 的请求不回答，出了错也不回答。程序断开或者服务重新启动时，安卓删掉所有手柄。
