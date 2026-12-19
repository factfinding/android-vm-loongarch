# 安卓虚拟机

在龙架构（LoongArch）的 Linux 上运行安卓：安卓在自己的虚拟机里，有自己的内核，不依赖宿主机的 binder 或容器。
这个仓库是桌面程序。安卓镜像、安卓里的服务和 QEMU 的补丁在别处。

名字还没有定，只写在 [src/core/appinfo.h](src/core/appinfo.h) 里。

## 结构

| 目录 | 内容 |
|---|---|
| `src/core` | 没有界面的部分：检查电脑、设置、镜像下载、QEMU 的参数和生命周期、和安卓里的服务通信 |
| `src/display` | 虚拟机的画面和输入。QEMU 在后台运行，画面经 D-Bus display（点对点，没有消息总线）交给程序，3D 画面不复制 |
| `src/app` | 界面（Qt Quick） |
| `docs` | [和安卓里的服务之间的协议](docs/agent-protocol.md)、[交给安卓的设置](docs/android-properties.md) |
| `tests` | 测试，以及代替安卓的小系统 |

QEMU 不是程序的子进程：程序退出或崩溃后虚拟机继续运行，下次打开程序会接上。

## 编译和测试

需要 Qt 6.5 以上、GLib、EGL。任何装了 Docker 的 Linux 上都可以用容器：

```bash
scripts/dev.sh image    # 第一次；国内可以加 MIRROR=https://mirrors.tuna.tsinghua.edu.cn/openeuler
scripts/dev.sh test     # 编译并运行测试
```

测试会用 QEMU 启动一个几 MB 的小系统，检查画面、触摸、按键、传文件、关机、重启和崩溃的处理。
没有显卡的地方只能测软件绘制，3D 画面要在真机上看。

## 环境变量

| 变量 | 作用 |
|---|---|
| `AVM_DATA_DIR`、`AVM_RUNTIME_DIR` | 换数据目录和套接字目录，默认是 `~/.local/share/android-vm` 和 `$XDG_RUNTIME_DIR/android-vm` |
| `AVM_QEMU` | 用别的 QEMU；它必须带 D-Bus display |
| `AVM_MANIFEST_URL` | 换安卓镜像的下载地址 |
| `AVM_ANY_ARCH` | 在别的处理器上也允许启动，只用来测试 |
