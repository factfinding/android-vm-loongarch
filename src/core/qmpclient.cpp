// SPDX-License-Identifier: GPL-3.0-or-later
#include "qmpclient.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>

#include <QJsonDocument>
#include <utility>

namespace avm {

QmpClient::QmpClient(QObject* parent) : QObject(parent) {
    connect(&socket_, &QLocalSocket::readyRead, this, &QmpClient::onReadyRead);
    connect(&socket_, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        if (e != QLocalSocket::PeerClosedError && !ready_) emit failed(socket_.errorString());
    });
    connect(&socket_, &QLocalSocket::disconnected, this, [this] {
        ready_ = false;
        dropReplies(QStringLiteral("QEMU closed the connection"));
        emit closed();
    });
}

QmpClient::~QmpClient() {
    // Closing the socket would call the functions above, which use members that are gone by then.
    socket_.disconnect(this);
}

void QmpClient::connectTo(const QString& socket) {
    socket_.abort();
    buffer_.clear();
    ready_ = false;
    socket_.connectToServer(socket);
}

void QmpClient::close() { socket_.abort(); }

void QmpClient::drain() {
    while (socket_.state() == QLocalSocket::ConnectedState && socket_.waitForReadyRead(0)) {
    }
}

void QmpClient::dropReplies(const QString& error) {
    const auto replies = std::exchange(replies_, {});
    for (const Reply& r : replies) {
        if (r) r({}, error);
    }
}

void QmpClient::execute(const QString& command, const QJsonObject& arguments, Reply reply, int fd) {
    QJsonObject o{{"execute", command}, {"id", nextId_}};
    if (!arguments.isEmpty()) o["arguments"] = arguments;
    if (!ready_ && command != QStringLiteral("qmp_capabilities")) {
        if (reply) reply({}, QStringLiteral("not connected to QEMU"));
        return;
    }
    const int id = nextId_++;
    replies_.insert(id, std::move(reply));
    if (!send(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n', fd)) {
        const Reply r = replies_.take(id);
        if (r) r({}, QString::fromLocal8Bit(strerror(errno)));
    }
}

// QLocalSocket cannot pass file descriptors, so every command goes out here. They are small and QEMU reads them
// at once; waiting for room in the socket does not happen in practice.
bool QmpClient::send(const QByteArray& line, int fd) {
    const int s = int(socket_.socketDescriptor());
    if (s < 0) {
        errno = ENOTCONN;
        return false;
    }
    qsizetype done = 0;
    while (done < line.size()) {
        iovec iov{const_cast<char*>(line.constData()) + done, size_t(line.size() - done)};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
        if (fd >= 0 && done == 0) {
            msg.msg_control = control;
            msg.msg_controllen = sizeof(control);
            cmsghdr* c = CMSG_FIRSTHDR(&msg);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &fd, sizeof(int));
        }
        const ssize_t n = sendmsg(s, &msg, MSG_NOSIGNAL);
        if (n > 0) {
            done += n;
        } else if (n < 0 && errno == EAGAIN) {
            pollfd p{s, POLLOUT, 0};
            if (poll(&p, 1, 1000) <= 0) return false;
        } else if (n < 0 && errno != EINTR) {
            return false;
        }
    }
    return true;
}

void QmpClient::onReadyRead() {
    buffer_ += socket_.readAll();
    for (qsizetype end; (end = buffer_.indexOf('\n')) >= 0;) {
        const QJsonDocument doc = QJsonDocument::fromJson(buffer_.first(end));
        buffer_.remove(0, end + 1);
        if (doc.isObject()) handle(doc.object());
    }
}

void QmpClient::handle(const QJsonObject& m) {
    if (m.contains("QMP")) {
        // The greeting
        execute(QStringLiteral("qmp_capabilities"), {}, [this](const QJsonValue&, const QString& error) {
            if (!error.isEmpty()) {
                emit failed(error);
                return;
            }
            ready_ = true;
            emit ready();
        });
        return;
    }
    if (m.contains("event")) {
        emit event(m["event"].toString(), m["data"].toObject());
        return;
    }
    const Reply r = replies_.take(m["id"].toInt(-1));
    if (!r) return;
    if (m.contains("error"))
        r({}, m["error"].toObject()["desc"].toString(QStringLiteral("unknown error")));
    else
        r(m["return"], {});
}

}  // namespace avm
