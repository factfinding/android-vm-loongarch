# 交给安卓的设置

程序每次启动虚拟机时，把和安卓有关的设置写在内核的启动参数里，每项是 `avm.名字="值"`。值里不能有双引号，程序会去掉。
安卓的 init 在读完各个 `build.prop` 之后用它们覆盖同名的属性，所以 `ro.` 开头的也能设置；
`persist.` 开头的也覆盖安卓自己存过的值。
代码是安卓源码树里 `system/core/init/property_service.cpp` 的 `LauncherProperties`。

init 只接受这张表里的名字，其他的忽略并写日志：

| 名字 | 内容 |
|---|---|
| `ro.product.manufacturer`、`ro.product.brand`、`ro.product.model` | 应用看到的机型；没有就用镜像自己的。各分区的同名属性（`ro.product.vendor.model` 等）一起改 |
| `persist.avm.gpu_identity` | 应用看到的显卡，例如 `mali-g710`；空的就是真实的 |
| `berberis.fz_ignore`、`berberis.fast_nan`、`berberis.fast_estimate` | 翻译的三个浮点设置，`0` 或 `1` |
| `persist.sys.timezone` | 电脑的时区 |
| `ro.product.locale` | 电脑的语言；用户在安卓里选了语言以后就不再起作用 |
| `ro.avm.adb` | `1` 时打开 5555 端口的 adb，第一次连接要在安卓里确认；`0`（镜像的默认值）时不启动 adbd，USB 调试也显示为关闭 |
