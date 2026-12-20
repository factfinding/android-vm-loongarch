// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QString>

namespace avm {

struct Paths;

struct GpuInfo {
    QString node;    // /dev/dri/renderD128
    QString driver;  // amdgpu
    bool hasScreen = false;  // a monitor is connected to it
};

struct HostFacts {
    QString arch;
    bool lvz = false, lsx = false, lbt = false;  // LoongArch: virtualization, vectors, binary translation
    bool kvmExists = false, kvmUsable = false;
    bool kvmHasLbt = false;  // only known when KVM can be used
    int cpus = 1;
    qint64 memoryMb = 0, memoryFreeMb = 0, diskFreeMb = 0;
    QList<GpuInfo> gpus;  // nodes that this user may open, the one to use first
    bool gpuMemoryInGuest = true;  // KVM can give the memory of a GPU to virtual machines
};

struct CheckResult {
    enum Level { Ok, Warning, Error };
    QString id;
    Level level = Ok;
    QString title;
    QString detail;
    bool fixable = false;  // the program can do something about it, see grantKvmCommand()
};

// The text of /proc/cpuinfo -> the three CPU features
void parseCpuInfo(const QByteArray& cpuinfo, HostFacts* facts);
// Puts the GPU to use first.
void sortGpus(QList<GpuInfo>* gpus);
bool kernelMapsGpuMemory(const QString& version);
HostFacts readHostFacts(const QString& dataDir);
QList<CheckResult> checkHost(const HostFacts& f);
bool canRun(const QList<CheckResult>& results);

// The command that lets this user use KVM: now, and after the next login too. It asks for the administrator's
// password through polkit.
QStringList grantKvmCommand(const QString& user);

}  // namespace avm
