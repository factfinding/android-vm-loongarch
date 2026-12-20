// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QStringList>
#include <utility>

#include "vmsettings.h"

namespace avm {

// Everything that the command line of QEMU depends on
struct QemuConfig {
    VmSettings settings;
    QString arch = QStringLiteral("loongarch64");  // x86_64 only runs the test guest of this source tree

    // The files of the Android image. A file that is not given is left out (the test guest has no disks).
    QString kernel, ramdisk, system, vendor;
    QString metadata, data;  // qcow2, made by the program
    QList<std::pair<QString, QString>> properties;  // settings for Android, see docs/android-properties.md

    QString renderNode;  // /dev/dri/renderD128; empty: no 3D
    QString gpuDriver;   // the host's kernel driver of that node
    bool gpuMemoryInGuest = true;  // see HostFacts
    QString pulseSocket;  // of PulseAudio or PipeWire; empty: ALSA

    QString qmpSocket, agentSocket, serialLog, pidFile;
    QString extraKernelArguments;
};

// "auto" becomes what is right for the host's GPU.
QString effectiveGpu(const QemuConfig& c);
QStringList qemuArguments(const QemuConfig& c);

}  // namespace avm
