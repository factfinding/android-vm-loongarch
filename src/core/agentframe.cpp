// SPDX-License-Identifier: GPL-3.0-or-later
#include "agentframe.h"

#include <QJsonDocument>
#include <QtEndian>

namespace avm {

namespace {
constexpr char kMagic[] = "\xA5\x5A";
}

QByteArray encodeFrame(AgentFrame::Kind kind, const QByteArray& payload) {
    QByteArray f(AgentFrame::kHeader, '\0');
    f[0] = kMagic[0];
    f[1] = kMagic[1];
    f[2] = char(kind);
    qToLittleEndian(quint32(payload.size()), f.data() + 4);
    return f + payload;
}

QByteArray encodeJson(const QJsonObject& message) {
    return encodeFrame(AgentFrame::Json, QJsonDocument(message).toJson(QJsonDocument::Compact));
}

QByteArray encodeData(quint32 stream, const QByteArray& bytes) {
    QByteArray p(4, '\0');
    qToLittleEndian(stream, p.data());
    return encodeFrame(AgentFrame::Data, p + bytes);
}

std::optional<AgentFrame> AgentFrameReader::next() {
    for (;;) {
        const qsizetype start = buffer_.indexOf(QByteArray::fromRawData(kMagic, 2));
        if (start < 0) {
            // The last byte may be the first half of the mark.
            buffer_ = buffer_.endsWith(kMagic[0]) ? buffer_.last(1) : QByteArray();
            return std::nullopt;
        }
        if (start > 0) buffer_.remove(0, start);
        if (buffer_.size() < AgentFrame::kHeader) return std::nullopt;
        const quint8 kind = quint8(buffer_[2]);
        const quint32 length = qFromLittleEndian<quint32>(buffer_.constData() + 4);
        const bool sane = (kind == AgentFrame::Json || kind == AgentFrame::Data) && buffer_[3] == 0 &&
                          length <= AgentFrame::kMaxPayload;
        if (!sane) {
            buffer_.remove(0, 2);
            continue;
        }
        if (buffer_.size() < AgentFrame::kHeader + qsizetype(length)) return std::nullopt;
        AgentFrame f{kind, buffer_.mid(AgentFrame::kHeader, length)};
        buffer_.remove(0, AgentFrame::kHeader + length);
        return f;
    }
}

}  // namespace avm
