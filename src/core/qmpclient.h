// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <functional>

namespace avm {

// QEMU's control connection (QMP): one JSON object per line
class QmpClient : public QObject {
    Q_OBJECT
public:
    // error is empty when the command succeeded.
    using Reply = std::function<void(const QJsonValue& result, const QString& error)>;

    explicit QmpClient(QObject* parent = nullptr);
    ~QmpClient() override;

    void connectTo(const QString& socket);
    void close();
    // Handles what has already arrived, without going back to the event loop.
    void drain();
    bool isReady() const { return ready_; }

    // Commands before ready() wait for it. fd, when given, goes along and stays the caller's to close.
    void execute(const QString& command, const QJsonObject& arguments = {}, Reply reply = {}, int fd = -1);

signals:
    void ready();
    void event(const QString& name, const QJsonObject& data);
    void failed(const QString& error);  // could not connect
    void closed();

private:
    void onReadyRead();
    void handle(const QJsonObject& message);
    bool send(const QByteArray& line, int fd);
    void dropReplies(const QString& error);

    QLocalSocket socket_;
    QByteArray buffer_;
    QHash<int, Reply> replies_;
    int nextId_ = 1;
    bool ready_ = false;
};

}  // namespace avm
