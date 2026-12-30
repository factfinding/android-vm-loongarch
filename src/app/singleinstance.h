// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLocalServer>
#include <QObject>
#include <QStringList>

namespace avm {

// Only one program at a time controls the virtual machine. The second start hands its arguments to the first.
class SingleInstance : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(const QString& socket, QObject* parent = nullptr);

    // False: another one is running and has taken the arguments.
    bool claim(const QStringList& arguments);
    // Another one is running.
    bool othersRunning() const;

signals:
    void arguments(const QStringList& arguments);

private:
    QString socket_;
    QLocalServer server_;
};

}  // namespace avm
