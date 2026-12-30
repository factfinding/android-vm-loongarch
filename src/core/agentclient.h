// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>

#include "agentframe.h"

class QFile;

namespace avm {

// Talks to the service in Android. The requests and events are described in docs/agent-protocol.md.
class AgentClient : public QObject {
    Q_OBJECT
public:
    // error is empty when the request succeeded.
    using Reply = std::function<void(const QJsonValue& result, const QString& error)>;
    using Progress = std::function<void(qint64 sent, qint64 total)>;

    explicit AgentClient(QObject* parent = nullptr);
    ~AgentClient() override;

    void connectTo(const QString& socket);
    void close();
    // Android starts again, the service will say hello when it is there.
    void restarted();
    // The service in Android answers.
    bool isOnline() const { return online_; }
    const QJsonObject& info() const { return info_; }

    void call(const QString& method, const QJsonObject& params = {}, Reply reply = {}, int timeoutMs = 10000);
    // A request without an answer, for what comes often, as the input of a gamepad
    void notify(const QString& method, const QJsonObject& params);
    // Sends a file, then calls the method with its stream number added to params.
    void sendFile(const QString& file, const QString& method, const QJsonObject& params, Progress progress,
                  Reply reply, int timeoutMs = 300000);

signals:
    void onlineChanged();
    void event(const QString& name, const QJsonObject& params);

private:
    struct Pending {
        Reply reply;
        QTimer* timeout;
    };
    struct Upload;

    void onReadyRead();
    void handle(const QJsonObject& message);
    void finish(int id, const QJsonValue& result, const QString& error);
    void setOnline(bool online, const QJsonObject& info = {});
    void pump(const std::shared_ptr<Upload>& u);

    QLocalSocket socket_;
    AgentFrameReader reader_;
    QHash<int, Pending> pending_;
    QHash<quint32, std::shared_ptr<Upload>> uploads_;
    QJsonObject info_;
    int nextId_ = 1;
    bool online_ = false;
};

}  // namespace avm
