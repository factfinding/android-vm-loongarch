// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <optional>

namespace avm {

// The bytes between the program and the service in Android, over a virtio serial port:
//   0xA5 0x5A, kind, 0, length (32 bits, little endian), payload
// The port is a byte stream that outlives both ends: after one of them restarts there can be the rest of an old
// frame in it. The reader therefore looks for the next frame that makes sense.
struct AgentFrame {
    enum Kind : quint8 {
        Json = 1,  // a request, reply or event, see docs/agent-protocol.md
        Data = 2,  // stream number (32 bits, little endian), bytes
    };
    quint8 kind = 0;
    QByteArray payload;

    static constexpr qsizetype kHeader = 8;
    static constexpr quint32 kMaxPayload = 16 * 1024 * 1024;
};

QByteArray encodeFrame(AgentFrame::Kind kind, const QByteArray& payload);
QByteArray encodeJson(const QJsonObject& message);
QByteArray encodeData(quint32 stream, const QByteArray& bytes);

class AgentFrameReader {
public:
    void feed(const QByteArray& bytes) { buffer_ += bytes; }
    std::optional<AgentFrame> next();
    void clear() { buffer_.clear(); }

private:
    QByteArray buffer_;
};

}  // namespace avm
