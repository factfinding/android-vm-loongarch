# 安卓虚拟机

在龙架构（LoongArch）的 Linux 上运行安卓应用和游戏。安卓 16 在自己的虚拟机里，有自己的内核，
所以不需要电脑的内核带 binder，也不要求 4 KiB 页面。ARM64 应用由内置的翻译器 Berberis 运行。

这是测试版，只在很少的电脑上试过，见[已知问题](#已知问题)。

## 安装

在[发布页](https://github.com/factfinding/android-vm-loongarch/releases)下载对应的安装包：

| 系统 | 安装包 |
|---|---|
| AOSC OS | `android-vm_版本_loongarch64.deb` |
| Debian（forky）、deepin 25 | `android-vm_版本_loong64.deb` |

```bash
sudo apt install ./android-vm_0.1.0_loongarch64.deb   # AOSC OS
sudo apt install ./android-vm_0.1.0_loong64.deb       # Debian、deepin
```

然后从应用菜单打开“安卓虚拟机”。第一次会下载约 1.7 GB 的安卓镜像，中断后可以接着下。
APK 可以拖进窗口安装，也可以在文件管理器里用右键菜单打开。

需要：

- 支持硬件虚拟化（LVZ）的龙架构处理器，系统内核开启了 KVM（有 `/dev/kvm`）；
- 新世界系统，glibc 2.38 以上；
- 建议 16 GB 内存。虚拟机默认用一半，最多 8 GB，可以在设置里改。

数据都在 `~/.local/share/android-vm`，卸载程序不会删除它们。

## 已知问题

- 完整试用只在一台电脑上做过：3A6000、AMD RX 480、AOSC OS。在 Debian forky 和 deepin 25 的干净系统里装过并启动过安卓，
  但没有在真正的 deepin 桌面上试过。
- AMD 以外的显卡用转发方式，还没有在 Intel 或 NVIDIA 显卡上试过。欢迎在 Issues 里反馈。
- 还没有按键映射、手柄、电脑输入法和共享文件夹。

## 相关的源码

- 安卓镜像和它的源码改动：[waydroid-loongarch64-builds](https://github.com/factfinding/waydroid-loongarch64-builds/releases/tag/android-vm)
  里的 `source-*.tar.gz`，包括虚拟机内核的补丁和安卓里的服务。
- 安装包自带的 QEMU 和 virglrenderer：[qemu](qemu) 里有我们的补丁和编译脚本。

下面是给开发者看的。

## 结构

| 目录 | 内容 |
|---|---|
| `src/core` | 没有界面的部分：检查电脑、设置、镜像下载、QEMU 的参数和生命周期、和安卓里的服务通信 |
| `src/display` | 虚拟机的画面和输入。QEMU 在后台运行，画面经 D-Bus display（点对点，没有消息总线）交给程序，3D 画面不复制 |
| `src/app` | 界面（Qt Quick） |
| `docs` | [和安卓里的服务之间的协议](docs/agent-protocol.md)、[交给安卓的设置](docs/android-properties.md) |
| `tests` | 测试，以及代替安卓的小系统 |
| `packaging` | 安装包里的桌面文件、权限规则和脚本 |
| `qemu` | 安装包自带的 QEMU 和 virglrenderer 的补丁、编译脚本 |

QEMU 不是程序的子进程：程序退出或崩溃后虚拟机继续运行，下次打开程序会接上。

## 镜像的下载

程序先取 `src/core/appinfo.h` 里 `kManifestUrl` 的清单，再按清单下载四个文件并校验，中断后接着下。
发布新镜像：把四个文件按 `scripts/manifest.py` 说的带版本号命名，用它生成 `manifest.json`，先传镜像，最后换清单。

## 编译和测试

需要 Qt 6.5 以上、GLib、EGL。任何装了 Docker 的 Linux 上都可以用容器：

```bash
scripts/dev.sh image    # 第一次；国内可以加 MIRROR=https://mirrors.tuna.tsinghua.edu.cn/openeuler
scripts/dev.sh test     # 编译并运行测试
```

测试会用 QEMU 启动一个几 MB 的小系统，检查画面、触摸、按键、传文件、关机、重启和崩溃的处理。
没有显卡的地方只能测软件绘制，3D 画面要在真机上看。

## 制作安装包

在龙架构上先用 `qemu/build.sh` 编译 QEMU（说明在脚本开头），再做出独立的程序目录，最后打包：

```bash
scripts/bundle.py 编译目录 输出目录        # 在容器里；带上 Qt、QEMU 和各自的许可证
scripts/package.py 输出目录 放安装包的目录  # 只需要 Python 和 xz
```

得到两个 `.deb`，内容相同，只是依赖的包名和处理器的叫法不同：`loongarch64` 给 AOSC OS，`loong64` 给 Debian 和 deepin。
要求 glibc 2.38 以上。显卡驱动、C/C++ 运行库和桌面的库用系统自己的，其余的都在 `/usr/lib/android-vm` 里。

安装后菜单里有“安卓虚拟机”，APK 文件的右键菜单里也有它。`packaging/70-android-vm.rules` 让正在使用电脑的用户可以用
`/dev/kvm`，不用加用户组，也不用重启。卸载不会删除 `~/.local/share/android-vm` 里的安卓和数据。

## 显卡

“自动”会选接着显示器的那块显卡，再按它的驱动决定方式：

| 显卡 | 方式 | OpenGL ES | Vulkan |
|---|---|---|---|
| AMD（`amdgpu`） | 直通：安卓里的驱动几乎直接使用显卡 | 有 | 有 |
| Intel（`xe`）和其他显卡 | 转发：由电脑上的驱动执行 | 有 | 电脑上有 Vulkan 驱动时有；要在屏幕上显示，它还得支持 `VK_EXT_image_drm_format_modifier` |
| 系统内核低于 6.13 | 转发 | 有 | 没有 |
| 没有 3D 显卡 | 处理器绘制，很慢 | 有 | 没有 |

Intel 也有直通，但只支持 `i915` 驱动，而龙架构的内核里只有 `xe`。转发方式目前只在 AMD 显卡上测过。

## 环境变量

| 变量 | 作用 |
|---|---|
| `AVM_DATA_DIR`、`AVM_RUNTIME_DIR` | 换数据目录和套接字目录，默认是 `~/.local/share/android-vm` 和 `$XDG_RUNTIME_DIR/android-vm` |
| `AVM_QEMU` | 用别的 QEMU；它必须带 D-Bus display |
| `AVM_MANIFEST_URL` | 换安卓镜像的下载地址 |
| `AVM_ANY_ARCH` | 在别的处理器上也允许启动，只用来测试 |

## 许可证

本仓库的代码是 [GPL-3.0 或更新版本](LICENSE)。安装包里的 QEMU（GPL-2.0）、virglrenderer（MIT）、Qt（LGPL-3.0）和其他库
沿用各自的许可证，清单和原文在 `/usr/lib/android-vm/share/licenses`。
