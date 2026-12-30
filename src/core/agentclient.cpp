// SPDX-License-Identifier: GPL-3.0-or-later
#include "agentclient.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <utility>

namespace avm {

namespace {
constexpr qint64 kChunk = 64 * 1024;
// How much may be under way before Android has confirmed it
constexpr qint64 kWindow = 1024 * 1024;
}  // namespace

struct AgentClient::Upload {
    quint32 stream = 0;
    std::unique_ptr<QFile> file;
    QString method;
    QJsonObject params;
    Progress progress;
    Reply reply;
    int timeoutMs = 0;
    qint64 sent = 0, confirmed = 0, size = 0;
};

AgentClient::AgentClient(QObject* parent) : QObject(parent) {
    connect(&socket_, &QLocalSocket::readyRead, this, &AgentClient::onReadyRead);
    connect(&socket_, &QLocalSocket::disconnected, this, [this] { setOnline(false); });
    connect(&socket_, &QLocalSocket::connected, this, [this] {
        // Android may have been running for long. When it is not, this waits in the port until it is.
        socket_.write(encodeJson({{"id", 0}, {"method", "hello"}}));
    });
}

AgentClient::~AgentClient() {
    // Closing the socket would call the functions above, which use members that are gone by then.
    socket_.disconnect(this);
}

void AgentClient::connectTo(const QString& socket) {
    close();
    socket_.connectToServer(socket);
}

void AgentClient::close() {
    socket_.abort();
    reader_.clear();
    setOnline(false);
}

void AgentClient::restarted() {
    reader_.clear();
    setOnline(false);
}

void AgentClient::setOnline(bool online, const QJsonObject& info) {
    // The service sends its "hello" when it starts, and answers ours, which may have waited for it.
    const QJsonValue session = info["session"];
    if (online && online_ && !session.isUndefined() && session == info_["session"]) return;
    // Also when it was online: a new "hello" means that the service has started again and forgot everything.
    const QString lost = QStringLiteral("Android 里的服务断开了");
    const auto uploads = std::exchange(uploads_, {});
    for (const auto& u : uploads) {
        if (u->reply) u->reply({}, lost);
    }
    const QList<int> ids = pending_.keys();
    for (int id : ids) finish(id, {}, lost);
    if (!online && !online_) return;
    online_ = online;
    info_ = info;
    emit onlineChanged();
}

void AgentClient::finish(int id, const QJsonValue& result, const QString& error) {
    const Pending p = pending_.take(id);
    if (p.timeout) p.timeout->deleteLater();
    if (p.reply) p.reply(result, error);
}

void AgentClient::call(const QString& method, const QJsonObject& params, Reply reply, int timeoutMs) {
    if (!online_) {
        if (reply) reply({}, QStringLiteral("Android 还没有准备好"));
        return;
    }
    const int id = nextId_++;
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, id, method] {
        finish(id, {}, QStringLiteral("Android 没有回应（%1）").arg(method));
    });
    timer->start(timeoutMs);
    pending_.insert(id, {std::move(reply), timer});
    QJsonObject o{{"id", id}, {"method", method}};
    if (!params.isEmpty()) o["params"] = params;
    socket_.write(encodeJson(o));
}

void AgentClient::notify(const QString& method, const QJsonObject& params) {
    if (online_) socket_.write(encodeJson({{"method", method}, {"params", params}}));
}

void AgentClient::sendFile(const QString& file, const QString& method, const QJsonObject& params,
                           Progress progress, Reply reply, int timeoutMs) {
    auto u = std::make_shared<Upload>();
    u->file = std::make_unique<QFile>(file);
    if (!u->file->open(QIODevice::ReadOnly)) {
        if (reply) reply({}, u->file->errorString());
        return;
    }
    u->size = u->file->size();
    u->method = method;
    u->params = params;
    u->progress = std::move(progress);
    u->reply = std::move(reply);
    u->timeoutMs = timeoutMs;
    call(QStringLiteral("file.begin"), {{"name", QFileInfo(file).fileName()}, {"size", u->size}},
         [this, u](const QJsonValue& result, const QString& error) {
             if (!error.isEmpty()) {
                 if (u->reply) u->reply({}, error);
                 return;
             }
             u->stream = quint32(result["stream"].toInteger());
             uploads_.insert(u->stream, u);
             pump(u);
         });
}

void AgentClient::pump(const std::shared_ptr<Upload>& u) {
    while (u->sent < u->size && u->sent - u->confirmed < kWindow) {
        const QByteArray bytes = u->file->read(kChunk);
        if (bytes.isEmpty()) {
            uploads_.remove(u->stream);
            call(QStringLiteral("file.cancel"), {{"stream", qint64(u->stream)}});
            if (u->reply) u->reply({}, u->file->errorString());
            return;
        }
        socket_.write(encodeData(u->stream, bytes));
        u->sent += bytes.size();
    }
    if (u->progress) u->progress(u->confirmed, u->size);
    if (u->confirmed < u->size) return;
    uploads_.remove(u->stream);
    QJsonObject params = u->params;
    params["stream"] = qint64(u->stream);
    call(u->method, params, u->reply, u->timeoutMs);
}

void AgentClient::onReadyRead() {
    reader_.feed(socket_.readAll());
    while (const auto f = reader_.next()) {
        if (f->kind != AgentFrame::Json) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(f->payload);
        if (doc.isObject()) handle(doc.object());
    }
}

void AgentClient::handle(const QJsonObject& m) {
    const QString name = m["event"].toString();
    const QJsonObject params = m["params"].toObject();
    if (name == QStringLiteral("hello") || (name.isEmpty() && m["id"].toInt(-1) == 0)) {
        setOnline(true, name.isEmpty() ? m["result"].toObject() : params);
    } else if (name == QStringLiteral("file.ack")) {
        if (const auto u = uploads_.value(quint32(params["stream"].toInteger()))) {
            u->confirmed = params["received"].toInteger();
            pump(u);
        }
    } else if (!name.isEmpty()) {
        emit event(name, params);
    } else if (m.contains("error")) {
        finish(m["id"].toInt(-1), {}, m["error"].toString(QStringLiteral("未知错误")));
    } else {
        finish(m["id"].toInt(-1), m["result"], {});
    }
}

}  // namespace avm
