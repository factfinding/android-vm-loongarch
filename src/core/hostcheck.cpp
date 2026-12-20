// SPDX-License-Identifier: GPL-3.0-or-later
#include "hostcheck.h"

#include <fcntl.h>
#include <linux/kvm.h>
#include <sys/ioctl.h>
#include <sys/sysinfo.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>
#include <QVersionNumber>
#include <algorithm>

namespace avm {

void parseCpuInfo(const QByteArray& cpuinfo, HostFacts* facts) {
    for (const QByteArray& line : cpuinfo.split('\n')) {
        if (!line.startsWith("features") && !line.startsWith("Features")) continue;
        const QList<QByteArray> words = line.mid(line.indexOf(':') + 1).simplified().split(' ');
        facts->lvz = words.contains("lvz");
        facts->lsx = words.contains("lsx");
        facts->lbt = words.contains("lbt_arm");
        return;
    }
}

namespace {

// Whether virtual machines get the CPU's registers for translating ARM code
bool kvmOffersLbt(int kvm) {
#if defined(__loongarch__)
    // linux/kvm.h of older systems does not have the names.
    constexpr quint32 kFeatureGroup = 0;  // KVM_LOONGARCH_VM_FEAT_CTRL
    constexpr quint64 kArmBt = 3;         // KVM_LOONGARCH_VM_FEAT_ARMBT
    const int vm = ioctl(kvm, KVM_CREATE_VM, 0);
    if (vm < 0) return false;
    kvm_device_attr attr{};
    attr.group = kFeatureGroup;
    attr.attr = kArmBt;
    const bool has = ioctl(vm, KVM_HAS_DEVICE_ATTR, &attr) == 0;
    close(vm);
    return has;
#else
    Q_UNUSED(kvm)
    return false;
#endif
}

// Whether a monitor is connected to the card of a render node
bool hasScreen(const QString& renderNode) {
    const QDir cards(QStringLiteral("/sys/class/drm/%1/device/drm").arg(renderNode));
    for (const QString& card : cards.entryList({QStringLiteral("card*")}, QDir::Dirs)) {
        const QDir connectors(cards.filePath(card));
        for (const QString& c : connectors.entryList({card + QStringLiteral("-*")}, QDir::Dirs)) {
            QFile status(connectors.filePath(c) + QStringLiteral("/status"));
            if (status.open(QIODevice::ReadOnly) && status.readAll().trimmed() == "connected") return true;
        }
    }
    return false;
}

QString gpuName(const QString& driver) {
    if (driver == QStringLiteral("amdgpu") || driver == QStringLiteral("radeon")) return QStringLiteral("AMD");
    if (driver == QStringLiteral("xe") || driver == QStringLiteral("i915")) return QStringLiteral("Intel");
    if (driver == QStringLiteral("nouveau")) return QStringLiteral("NVIDIA");
    return driver;
}

}  // namespace

void sortGpus(QList<GpuInfo>* gpus) {
    // The desktop runs on the GPU with the monitor, and it cannot always show what another one has drawn
    // (an Intel GPU next to an AMD GPU without a monitor does not). Among equals AMD is the fastest here.
    std::stable_sort(gpus->begin(), gpus->end(), [](const GpuInfo& a, const GpuInfo& b) {
        const auto rank = [](const GpuInfo& g) {
            return (g.hasScreen ? 0 : 2) + (g.driver == QStringLiteral("amdgpu") ? 0 : 1);
        };
        return rank(a) < rank(b);
    });
}

bool kernelMapsGpuMemory(const QString& version) {
    // QEMU's manual asks for Linux 6.13: older KVM refuses some pages of a GPU, which stops the machine.
    return QVersionNumber::fromString(version) >= QVersionNumber(6, 13);
}

HostFacts readHostFacts(const QString& dataDir) {
    HostFacts f;
    f.arch = QSysInfo::currentCpuArchitecture();
    f.cpus = QThread::idealThreadCount();
    QFile cpuinfo(QStringLiteral("/proc/cpuinfo"));
    if (cpuinfo.open(QIODevice::ReadOnly)) parseCpuInfo(cpuinfo.readAll(), &f);

    f.kvmExists = QFileInfo::exists(QStringLiteral("/dev/kvm"));
    if (const int kvm = open("/dev/kvm", O_RDWR | O_CLOEXEC); kvm >= 0) {
        f.kvmUsable = ioctl(kvm, KVM_GET_API_VERSION, 0) == KVM_API_VERSION;
        if (f.kvmUsable) f.kvmHasLbt = kvmOffersLbt(kvm);
        close(kvm);
    }

    QFile meminfo(QStringLiteral("/proc/meminfo"));
    if (meminfo.open(QIODevice::ReadOnly)) {
        for (const QByteArray& line : meminfo.readAll().split('\n')) {
            const qint64 kb = line.mid(line.indexOf(':') + 1).simplified().split(' ').value(0).toLongLong();
            if (line.startsWith("MemTotal:")) f.memoryMb = kb / 1024;
            if (line.startsWith("MemAvailable:")) f.memoryFreeMb = kb / 1024;
        }
    }
    // The directory may not be there yet.
    QString d = dataDir;
    while (!QFileInfo::exists(d) && d.size() > 1) d = QFileInfo(d).path();
    f.diskFreeMb = QStorageInfo(d).bytesAvailable() / 1024 / 1024;

    for (const QString& n : QDir(QStringLiteral("/dev/dri")).entryList({QStringLiteral("renderD*")}, QDir::System)) {
        const QString node = QStringLiteral("/dev/dri/") + n;
        if (access(QFile::encodeName(node).constData(), R_OK | W_OK) != 0) continue;
        const QString driver = QFileInfo(QStringLiteral("/sys/class/drm/%1/device/driver").arg(n)).canonicalFilePath();
        f.gpus.append({node, QFileInfo(driver).fileName(), hasScreen(n)});
    }
    sortGpus(&f.gpus);
    f.gpuMemoryInGuest = kernelMapsGpuMemory(QSysInfo::kernelVersion());
    return f;
}

QList<CheckResult> checkHost(const HostFacts& f) {
    using R = CheckResult;
    QList<R> r;
    if (f.arch != QStringLiteral("loongarch64")) {
        // Only the test guest of this source tree runs elsewhere.
        r.append({"cpu", qEnvironmentVariableIsSet("AVM_ANY_ARCH") ? R::Warning : R::Error, "处理器",
                  QStringLiteral("只支持龙架构（LoongArch），这台电脑是 %1").arg(f.arch)});
    } else if (!f.lvz || !f.lsx) {
        r.append({"cpu", R::Error, "处理器", f.lvz ? "处理器没有向量指令（LSX）" : "处理器不支持虚拟化（LVZ）"});
    } else if (!f.lbt) {
        r.append({"cpu", R::Warning, "处理器", "没有二进制翻译指令（LBT），手机应用会比较慢"});
    } else {
        r.append({"cpu", R::Ok, "处理器", "支持虚拟化和二进制翻译"});
    }

    if (!f.kvmExists) {
        r.append({"kvm", R::Error, "虚拟化", "系统内核没有打开 KVM"});
    } else if (!f.kvmUsable) {
        r.append({"kvm", R::Error, "虚拟化", "当前用户没有使用 KVM 的权限，需要授权一次", true});
    } else if (f.lbt && !f.kvmHasLbt) {
        r.append({"kvm", R::Warning, "虚拟化", "系统内核不让虚拟机使用二进制翻译指令，手机应用会比较慢；升级内核可以解决"});
    } else {
        r.append({"kvm", R::Ok, "虚拟化", "可以使用"});
    }

    if (f.gpus.isEmpty()) {
        r.append({"gpu", R::Warning, "显卡", "没有可用的 3D 显卡，画面会很慢"});
    } else if (!f.gpuMemoryInGuest) {
        r.append({"gpu", R::Warning, "显卡", gpuName(f.gpus.first().driver) + "，系统内核低于 6.13，3D 会比较慢，也没有 Vulkan；升级内核可以解决"});
    } else if (f.gpus.first().driver != QStringLiteral("amdgpu")) {
        r.append({"gpu", R::Warning, "显卡", gpuName(f.gpus.first().driver) + "，可以使用 3D，但没有 AMD 显卡那么快"});
    } else {
        r.append({"gpu", R::Ok, "显卡", "AMD，支持完整的 3D 加速"});
    }

    const QString memory = QStringLiteral("共 %1 GB").arg((f.memoryMb + 512) / 1024);
    if (f.memoryMb < 7000)
        r.append({"memory", R::Warning, "内存", memory + "，建议 16 GB 以上"});
    else
        r.append({"memory", R::Ok, "内存", memory});

    const QString disk = QStringLiteral("剩余 %1 GB").arg(f.diskFreeMb / 1024);
    if (f.diskFreeMb < 5 * 1024)
        r.append({"disk", R::Error, "硬盘", disk + "，至少需要 5 GB"});
    else if (f.diskFreeMb < 20 * 1024)
        r.append({"disk", R::Warning, "硬盘", disk + "，装大型游戏可能不够"});
    else
        r.append({"disk", R::Ok, "硬盘", disk});
    return r;
}

bool canRun(const QList<CheckResult>& results) {
    return std::none_of(results.begin(), results.end(),
                        [](const CheckResult& r) { return r.level == CheckResult::Error; });
}

QStringList grantKvmCommand(const QString& user) {
    // The group is for later logins. The ACL works at once; without setfacl the user has to log in again.
    return {QStringLiteral("pkexec"), QStringLiteral("/bin/sh"), QStringLiteral("-c"),
            QStringLiteral("usermod -aG kvm \"$1\"; setfacl -m \"u:$1:rw\" /dev/kvm"), QStringLiteral("sh"), user};
}

}  // namespace avm
