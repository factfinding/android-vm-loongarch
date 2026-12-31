// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

namespace avm {

// Where things are. The program is a directory that runs from anywhere; everything that it writes is in the
// user's data directory, so that a new version of the program replaces only its own files.
struct Paths {
    QString program;  // <unpacked directory>
    QString data;     // ~/.local/share/<id>, or $AVM_DATA_DIR
    QString runtime;  // $XDG_RUNTIME_DIR/<id>: sockets. Short, because a socket path has at most 107 bytes.

    static Paths standard();

    QString qemu() const;     // $AVM_QEMU, or the QEMU that comes with the program
    QString qemuImg() const;  // beside it
    QString images() const { return data + QStringLiteral("/images"); }
    QString vm() const { return data + QStringLiteral("/vm"); }
    QString settingsFile() const { return vm() + QStringLiteral("/settings.json"); }
    QString keyMappingsFile() const { return data + QStringLiteral("/keymaps.json"); }
    QString translationFile() const { return data + QStringLiteral("/translation.json"); }
    QString qemuLog() const { return vm() + QStringLiteral("/qemu.log"); }
    QString serialLog() const { return vm() + QStringLiteral("/android.log"); }
    QString pidFile() const { return runtime + QStringLiteral("/qemu.pid"); }
    QString qmpSocket() const { return runtime + QStringLiteral("/qmp"); }
    QString agentSocket() const { return runtime + QStringLiteral("/agent"); }

    // Makes the directories; false when one cannot be made.
    bool create() const;
};

}  // namespace avm
