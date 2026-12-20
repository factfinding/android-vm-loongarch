// SPDX-License-Identifier: GPL-3.0-or-later
#include "qemuargs.h"

namespace avm {

namespace {

// A comma ends an option's value in QEMU; a doubled one is part of it.
QString esc(QString path) { return path.replace(u',', QStringLiteral(",,")); }

}  // namespace

QString effectiveGpu(const QemuConfig& c) {
    if (c.renderNode.isEmpty()) return QStringLiteral("2d");
    if (c.settings.gpu != QStringLiteral("auto")) return c.settings.gpu;
    // OpenGL goes through the host's driver, without Vulkan. The other two need the GPU's memory in the guest.
    if (!c.gpuMemoryInGuest) return QStringLiteral("virgl");
    // Native context: the guest uses the host's GPU driver almost directly. On LoongArch only amdgpu has it:
    // virglrenderer knows Intel's i915 too, but not xe, and Linux has i915 only for x86.
    if (c.gpuDriver == QStringLiteral("amdgpu")) return QStringLiteral("native");
    // OpenGL as with virgl, and Vulkan through the host's driver, when the host has one for the GPU
    return QStringLiteral("venus");
}

QStringList qemuArguments(const QemuConfig& c) {
    const VmSettings& s = c.settings;
    const bool la64 = c.arch == QStringLiteral("loongarch64");
    const QString gpu = effectiveGpu(c);
    const bool gl = gpu != QStringLiteral("2d");
    const bool hostmem = gpu == QStringLiteral("native") || gpu == QStringLiteral("venus");

    QString machine = la64 ? QStringLiteral("virt") : QStringLiteral("q35");
    // The guest maps GPU memory through a window of 4 GiB, which needs the high PCI range.
    if (la64 && hostmem) machine += QStringLiteral(",highmem-mmio=on,highmem-mmio-size=64G");

    QStringList a{QStringLiteral("-name"), QStringLiteral("android-vm"), QStringLiteral("-nodefaults"),
                  QStringLiteral("-no-user-config")};
    const auto add = [&a](const char* option, const QString& value) {
        a << QString::fromLatin1(option) << value;
    };
    add("-machine", machine + QStringLiteral(",memory-backend=ram"));
    if (la64) {
        add("-accel", QStringLiteral("kvm"));
        add("-cpu", QStringLiteral("host"));
    } else {
        add("-accel", QStringLiteral("kvm"));
        add("-accel", QStringLiteral("tcg"));
    }
    add("-smp", QString::number(s.cpus));
    add("-m", QStringLiteral("%1M").arg(s.memoryMb));
    add("-object", QStringLiteral("memory-backend-memfd,id=ram,size=%1M,share=on").arg(s.memoryMb));

    add("-kernel", c.kernel);
    if (!c.ramdisk.isEmpty()) add("-initrd", c.ramdisk);
    QString cmdline = QStringLiteral("loglevel=4 printk.devkmsg=on panic=-1 androidboot.hardware=vm "
                                     "androidboot.serialno=androidvm androidboot.vulkan=%1 "
                                     "androidboot.lcd_density=%2")
                          .arg(gpu == QStringLiteral("native") ? QStringLiteral("radeon") : QStringLiteral("virtio"))
                          .arg(s.dpi);
    if (!c.serialLog.isEmpty()) cmdline.prepend(QStringLiteral("console=ttyS0,115200 "));
    for (const auto& [name, value] : c.properties) {
        // Android's reader knows quotes, but no way to write one inside of them.
        QString v = value;
        cmdline += QStringLiteral(" avm.%1=\"%2\"").arg(name, v.remove(u'"'));
    }
    if (!c.extraKernelArguments.isEmpty()) cmdline += u' ' + c.extraKernelArguments;
    add("-append", cmdline);

    // The order gives vda, vdb, vdc and vdd, see fstab.vm in the Android tree. Every device has a fixed
    // address, because Android finds the disks and the GPU by it.
    const struct {
        const char* id;
        const QString& file;
        bool writable;
        int slot;
    } disks[] = {{"system", c.system, false, 0x4},
                 {"vendor", c.vendor, false, 0x5},
                 {"metadata", c.metadata, true, 0x6},
                 {"data", c.data, true, 0x7}};
    for (const auto& d : disks) {
        if (d.file.isEmpty()) continue;
        const QString id = QString::fromLatin1(d.id);
        add("-drive", QStringLiteral("if=none,id=%1,format=%2,file=%3").arg(
                          id,
                          d.writable ? QStringLiteral("qcow2,discard=unmap") : QStringLiteral("raw,readonly=on"),
                          esc(d.file)));
        add("-device", QStringLiteral("virtio-blk-pci,drive=%1,addr=0x%2").arg(id).arg(d.slot, 0, 16));
    }

    QString net = QStringLiteral("user,id=net");
    if (s.adb) net += QStringLiteral(",hostfwd=tcp:127.0.0.1:%1-:5555").arg(s.adbPort);
    add("-netdev", net);
    add("-device", QStringLiteral("virtio-net-pci,netdev=net,addr=0x8"));

    QString gpuDevice = gl ? QStringLiteral("virtio-gpu-gl-pci") : QStringLiteral("virtio-gpu-pci");
    if (gpu == QStringLiteral("native")) gpuDevice += QStringLiteral(",blob=on,drm_native_context=on,hostmem=4G");
    if (gpu == QStringLiteral("venus")) gpuDevice += QStringLiteral(",blob=on,venus=on,hostmem=4G");
    add("-device", gpuDevice + QStringLiteral(",xres=%1,yres=%2,addr=0x9").arg(s.width).arg(s.height));
    // Only the program itself gets the picture: it hands QEMU a socket over QMP, no message bus takes part.
    add("-display", QStringLiteral("dbus,p2p=yes,gl=%1%2")
                        .arg(gl ? QStringLiteral("on") : QStringLiteral("off"),
                             gl ? QStringLiteral(",rendernode=") + esc(c.renderNode) : QString()));

    add("-device", QStringLiteral("virtio-rng-pci,addr=0xa"));
    add("-device", QStringLiteral("virtio-keyboard-pci,addr=0xc"));
    add("-device", QStringLiteral("virtio-multitouch-pci,addr=0xd"));
    if (s.sound) {
        // The guest's driver stops for ever when QEMU takes its whole buffer at once, so QEMU's must be small.
        // Without its address QEMU wants to see the pid file of PulseAudio, which is not there before the first sound.
        const QString driver = c.pulseSocket.isEmpty() ? QStringLiteral("alsa")
                                                       : QStringLiteral("pa,server=unix:") + esc(c.pulseSocket);
        add("-audiodev", driver + QStringLiteral(",id=snd,in.fixed-settings=off,out.fixed-settings=off,"
                                                 "out.buffer-length=20000"));
        add("-device", QStringLiteral("virtio-sound-pci,audiodev=snd,streams=%1,addr=0xe").arg(s.microphone ? 2 : 1));
    }
    if (!c.agentSocket.isEmpty()) {
        add("-chardev", QStringLiteral("socket,id=agent,path=%1,server=on,wait=off").arg(esc(c.agentSocket)));
        add("-device", QStringLiteral("virtio-serial-pci,id=ports,addr=0xb"));
        add("-device", QStringLiteral("virtserialport,bus=ports.0,chardev=agent,name=avm.agent"));
    }

    if (c.serialLog.isEmpty()) {
        add("-serial", QStringLiteral("none"));
    } else {
        add("-chardev", QStringLiteral("file,id=serial,path=%1").arg(esc(c.serialLog)));
        add("-serial", QStringLiteral("chardev:serial"));
    }
    add("-chardev", QStringLiteral("socket,id=qmp,path=%1,server=on,wait=off").arg(esc(c.qmpSocket)));
    add("-object", QStringLiteral("monitor-qmp,id=monitor,chardev=qmp"));
    if (!c.pidFile.isEmpty()) add("-pidfile", c.pidFile);
    return a;
}

}  // namespace avm
