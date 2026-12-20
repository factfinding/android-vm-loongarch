// SPDX-License-Identifier: GPL-3.0-or-later
#include "vmsettings.h"

#include <QFile>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QStringList>
#include <QTimeZone>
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
    // Android's properties hold 91 bytes. They go over the kernel's command line.
    for (QString* t : {&manufacturer, &brand, &model, &gpuIdentity}) {
        t->removeIf([](QChar c) { return c.unicode() < 0x20 || c.unicode() == 0x7f; });
        *t = t->trimmed();
        while (t->toUtf8().size() > 91) t->chop(1);
    }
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
            {"gpu", gpu},
            {"clipboard", clipboard},
            {"manufacturer", manufacturer},
            {"brand", brand},
            {"model", model},
            {"gpuIdentity", gpuIdentity},
            {"ignoreFz", ignoreFz},
            {"fastNan", fastNan},
            {"fastEstimate", fastEstimate}};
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
    s.clipboard = o["clipboard"].toBool(d.clipboard);
    s.manufacturer = o["manufacturer"].toString(d.manufacturer);
    s.brand = o["brand"].toString(d.brand);
    s.model = o["model"].toString(d.model);
    s.gpuIdentity = o["gpuIdentity"].toString(d.gpuIdentity);
    s.ignoreFz = o["ignoreFz"].toBool(d.ignoreFz);
    s.fastNan = o["fastNan"].toBool(d.fastNan);
    s.fastEstimate = o["fastEstimate"].toBool(d.fastEstimate);
    s.clamp();
    return s;
}

QList<std::pair<QString, QString>> androidProperties(const VmSettings& s) {
    QList<std::pair<QString, QString>> r;
    const auto add = [&r](const char* name, const QString& value, bool always = false) {
        if (always || !value.isEmpty()) r.append({QString::fromLatin1(name), value});
    };
    const auto onOff = [](bool on) { return on ? QStringLiteral("1") : QStringLiteral("0"); };
    add("ro.product.manufacturer", s.manufacturer);
    add("ro.product.brand", s.brand);
    add("ro.product.model", s.model);
    // Android stores it, so that leaving it out would keep an older one.
    add("persist.waydroid.gpu_identity", s.gpuIdentity, true);
    add("berberis.fz_ignore", onOff(s.ignoreFz));
    add("berberis.fast_nan", onOff(s.fastNan));
    add("berberis.fast_estimate", onOff(s.fastEstimate));
    add("ro.avm.adb", onOff(s.adb));
    // The computer's time zone, and its language until the user chooses another one in Android
    const QByteArray zone = QTimeZone::systemTimeZoneId();
    if (zone.contains('/')) add("persist.sys.timezone", QString::fromLatin1(zone));
    const QString language = QLocale::system().name();
    if (language.contains(u'_')) add("ro.product.locale", QString(language).replace(u'_', u'-'));
    return r;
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
