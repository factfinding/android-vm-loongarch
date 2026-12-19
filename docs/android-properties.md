# 交给安卓的设置

程序每次启动虚拟机时，把和安卓有关的设置写成 `名字=值` 的文本，一行一个，UTF-8，经 QEMU 的 fw_cfg 交给安卓，
项目名是 `opt/avm/properties`。安卓里读的位置是 `/sys/firmware/qemu_fw_cfg/by_name/opt/avm/properties/raw`，
由 init 在第二阶段、读 `build.prop` 之前读一次，所以 `ro.` 开头的也能设置。

init 只接受这张表里的名字，其他的忽略并写日志：

| 名字 | 内容 |
|---|---|
| `ro.product.manufacturer`、`ro.product.brand`、`ro.product.model` | 应用看到的机型；没有这一行就用镜像自己的。各分区的同名属性（`ro.product.vendor.model` 等）一起改 |
| `persist.waydroid.gpu_identity` | 应用看到的显卡，例如 `mali-g710`；没有这一行就是真实的 |
| `berberis.fz_ignore`、`berberis.fast_nan`、`berberis.fast_estimate` | 翻译的三个浮点设置，`0` 或 `1` |
| `ro.avm.adb` | `1` 时打开 5555 端口的 adb，`0` 时不启动 adbd |

运行中也能改的设置走服务的 `props.set`，见 [agent-protocol.md](agent-protocol.md)。
