// SPDX-License-Identifier: GPL-3.0-or-later
#include "vmsettings.h"

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStringList>
#include <algorithm>

namespace avm {

void VmSettings::clamp() {
    cpus = std::clamp(cpus, kMinCpus, kMaxCpus);
    memoryMb = std::clamp(memoryMb, kMinMemoryMb, kMaxMemoryMb);
    // Video encoders and tiled buffers want even sizes.
    width = std::clamp(width, kMinSide, kMaxSide) & ~1;
    height = std::clamp(height, kMinSide, kMaxSide) & ~1;
    dpi = std::clamp(dpi, kMinDpi, kMaxDpi);
    dataDiskGb = std::clamp(dataDiskGb, kMinDiskGb, kMaxDiskGb);
    if (adbPort < 1024 || adbPort > 65535) adbPort = 5565;
    static const QStringList kGpus{QStringLiteral("auto"), QStringLiteral("native"), QStringLiteral("venus"),
                                   QStringLiteral("virgl"), QStringLiteral("2d")};
    if (!kGpus.contains(gpu)) gpu = QStringLiteral("auto");
}

VmSettings VmSettings::forHost(int hostCpus, qint64 hostMemoryMb) {
    VmSettings s;
    s.cpus = std::clamp(hostCpus, 2, 8);
    // Leave the host at least half of its memory.
    s.memoryMb = int(std::clamp<qint64>(hostMemoryMb / 2 / 1024, 3, 8) * 1024);
    return s;
}

QJsonObject VmSettings::toJson() const {
    return {{"cpus", cpus},
            {"memoryMb", memoryMb},
            {"width", width},
            {"height", height},
            {"dpi", dpi},
            {"dataDiskGb", dataDiskGb},
            {"sound", sound},
            {"microphone", microphone},
            {"adb", adb},
            {"adbPort", adbPort},
            {"gpu", gpu}};
}

VmSettings VmSettings::fromJson(const QJsonObject& o, const VmSettings& d) {
    VmSettings s;
    s.cpus = o["cpus"].toInt(d.cpus);
    s.memoryMb = o["memoryMb"].toInt(d.memoryMb);
    s.width = o["width"].toInt(d.width);
    s.height = o["height"].toInt(d.height);
    s.dpi = o["dpi"].toInt(d.dpi);
    s.dataDiskGb = o["dataDiskGb"].toInt(d.dataDiskGb);
    s.sound = o["sound"].toBool(d.sound);
    s.microphone = o["microphone"].toBool(d.microphone);
    s.adb = o["adb"].toBool(d.adb);
    s.adbPort = o["adbPort"].toInt(d.adbPort);
    s.gpu = o["gpu"].toString(d.gpu);
    s.clamp();
    return s;
}

VmSettings loadSettings(const QString& file, const VmSettings& defaults, QString* error) {
    if (error) error->clear();
    QFile f(file);
    if (!f.exists()) return defaults;
    QString e;
    if (f.open(QIODevice::ReadOnly)) {
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (doc.isObject()) return VmSettings::fromJson(doc.object(), defaults);
        e = pe.errorString();
    } else {
        e = f.errorString();
    }
    if (error) *error = file + QStringLiteral(": ") + e;
    return defaults;
}

bool saveSettings(const QString& file, const VmSettings& s, QString* error) {
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(s.toJson()).toJson());
        if (f.commit()) return true;
    }
    if (error) *error = file + QStringLiteral(": ") + f.errorString();
    return false;
}

}  // namespace avm
