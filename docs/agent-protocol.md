# 程序和安卓里的服务之间的协议

通道是一个 virtio 串口，名字是 `avm.agent`，主机一侧是 `$XDG_RUNTIME_DIR/<id>/agent` 这个 Unix 套接字。
只有能打开这个套接字的用户能控制安卓。

## 帧

`A5 5A`、类型（1 字节）、`0`、长度（4 字节，小端）、内容。类型 1 是 JSON，类型 2 是文件内容（流号 4 字节小端，后面是数据）。
内容最多 16 MiB。任何一端重启后，通道里可能留有半个旧帧，读的一方要跳到下一个合理的帧头。

## 消息

- 请求：`{"id": 7, "method": "apps.list", "params": {...}}`
- 回答：`{"id": 7, "result": ...}` 或 `{"id": 7, "error": "说明"}`
- 事件（安卓发出，不用回答）：`{"event": "apps.changed", "params": {...}}`

服务启动时发 `hello` 事件；程序连上时发一个 `id` 为 0 的 `hello` 请求。两者内容一样：`{"protocol": 1, "android": "16", "build": "..."}`。
收到 `hello` 就表示对方是新启动的，之前没有完成的请求全部作废。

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
| `key` | `key`: `back`、`home`、`recents`、`volume_up`、`volume_down`、`power` | |
| `rotate` | | 横竖屏切换 |
| `clipboard.set` | `text` | |
| `power` | `action`: `shutdown`、`reboot` | |
| `props.get` / `props.set` | `names` / `values` | 机型和翻译设置用到的属性，只接受名单里的名字 |
| `translation.ctl` | `arguments` | `berberis_aot ctl` 的 JSON |

| 事件 | 参数 |
|---|---|
| `hello` | 见上 |
| `file.ack` | `stream`, `received`：程序最多比它多发 1 MiB |
| `clipboard` | `text` |
| `apps.changed` | |
| `foreground` | `package`, `label`, `orientation` |
