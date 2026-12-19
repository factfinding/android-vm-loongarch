// SPDX-License-Identifier: GPL-3.0-or-later
#include "paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "appinfo.h"

namespace avm {

Paths Paths::standard() {
    Paths p;
    const QString id = QString::fromLatin1(kAppId);
    // <program>/bin/<executable>
    p.program = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/.."));
    p.data = qEnvironmentVariable("AVM_DATA_DIR");
    if (p.data.isEmpty())
        p.data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u'/' + id;
    p.runtime = qEnvironmentVariable("AVM_RUNTIME_DIR");
    if (p.runtime.isEmpty())
        p.runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + u'/' + id;
    return p;
}

QString Paths::qemu() const {
    const QString own = qEnvironmentVariable("AVM_QEMU");
    if (!own.isEmpty()) return own;
    return program + QStringLiteral("/bin/qemu-system-") + QSysInfo::currentCpuArchitecture();
}

QString Paths::qemuImg() const { return QFileInfo(qemu()).path() + QStringLiteral("/qemu-img"); }

bool Paths::create() const {
    for (const QString& d : {data, images(), vm(), runtime}) {
        if (!QDir().mkpath(d)) return false;
    }
    // Who can open the sockets controls Android.
    return QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

}  // namespace avm
