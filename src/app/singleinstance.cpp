// SPDX-License-Identifier: GPL-3.0-or-later

#include "singleinstance.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>

namespace avm {

SingleInstance::SingleInstance(const QString& socket, QObject* parent) : QObject(parent), socket_(socket) {
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server_, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket* s = server_.nextPendingConnection()) {
            connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QLocalSocket::readyRead, this, [this, s] {
                if (!s->canReadLine()) return;
                QStringList list;
                const QJsonArray a = QJsonDocument::fromJson(s->readLine()).array();
                for (const QJsonValue v : a) list << v.toString();
                s->write("ok\n");
                s->disconnectFromServer();
                emit arguments(list);
            });
        }
    });
}

bool SingleInstance::othersRunning() const {
    QLocalSocket s;
    s.connectToServer(socket_);
    return s.waitForConnected(500);
}

bool SingleInstance::claim(const QStringList& arguments) {
    // Relative file names mean something else in the other one.
    QStringList list = arguments;
    for (QString& a : list) {
        if (!a.startsWith(u'-') && !a.startsWith(QStringLiteral("file:")) && QFile::exists(a))
            a = QDir::current().absoluteFilePath(a);
    }
    QLocalSocket s;
    s.connectToServer(socket_);
    if (s.waitForConnected(1000)) {
        s.write(QJsonDocument(QJsonArray::fromStringList(list)).toJson(QJsonDocument::Compact) + '\n');
        s.waitForReadyRead(3000);
        return false;
    }
    QLocalServer::removeServer(socket_);  // left over from a crash
    if (!server_.listen(socket_)) qWarning("%s: %s", qPrintable(socket_), qPrintable(server_.errorString()));
    return true;
}

}  // namespace avm
