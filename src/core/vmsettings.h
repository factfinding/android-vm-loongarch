// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QString>

namespace avm {

// What the user can set for the virtual machine. It takes effect at the next start.
struct VmSettings {
    int cpus = 4;
    int memoryMb = 6144;
    int width = 1920;
    int height = 1080;
    int dpi = 240;
    int dataDiskGb = 128;  // The file grows with its content. Only used when the disk is made.
    bool sound = true;
    bool microphone = false;
    bool adb = false;  // Anybody on this computer can control Android while it is on.
    int adbPort = 5565;
    QString gpu = QStringLiteral("auto");  // auto, native, venus, virgl or 2d
    bool clipboard = true;  // the same text on both sides

    // What apps see of the device. Empty: the image's own.
    QString manufacturer, brand, model;
    QString gpuIdentity;  // a name that the image knows, as mali-g710; empty: the real one

    // Faster floating point with small differences from ARM processors
    bool ignoreFz = true, fastNan = true, fastEstimate = true;

    static constexpr int kMinCpus = 1, kMaxCpus = 64;
    static constexpr int kMinMemoryMb = 2048, kMaxMemoryMb = 262144;
    static constexpr int kMinSide = 320, kMaxSide = 7680;
    static constexpr int kMinDpi = 80, kMaxDpi = 640;
    static constexpr int kMinDiskGb = 16, kMaxDiskGb = 4096;

    // Puts every value into its range.
    void clamp();
    // Good values for a computer with so many processors and so much memory
    static VmSettings forHost(int cpus, qint64 memoryMb);

    QJsonObject toJson() const;
    static VmSettings fromJson(const QJsonObject& o, const VmSettings& defaults);

    bool operator==(const VmSettings&) const = default;
};

// The settings that Android itself needs, as names and values. Its init reads them at every start, see
// docs/android-properties.md.
QList<std::pair<QString, QString>> androidProperties(const VmSettings& s);

// Reads the file. Missing or damaged: the defaults; error then says what is wrong, and is empty otherwise.
VmSettings loadSettings(const QString& file, const VmSettings& defaults, QString* error = nullptr);
bool saveSettings(const QString& file, const VmSettings& s, QString* error = nullptr);

}  // namespace avm
