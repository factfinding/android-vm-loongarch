// SPDX-License-Identifier: GPL-3.0-or-later
#include "keymapping.h"

#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace avm {

namespace {

constexpr struct {
    KeyControl::Kind kind;
    const char* name;
} kKinds[] = {{KeyControl::Kind::Tap, "tap"}, {KeyControl::Kind::Stick, "stick"}, {KeyControl::Kind::Look, "look"}};

bool validKey(int k) { return (k > 0 && k < 0x100) || (k >= buttons::kLeft && k <= buttons::kExtra); }

double part(const QJsonValue& v, double fallback, double low, double high) {
    const double d = v.toDouble(fallback);
    return std::isfinite(d) ? std::clamp(d, low, high) : fallback;
}

}  // namespace

QJsonArray KeyMapping::toJson() const {
    QJsonArray a;
    for (const KeyControl& c : controls) {
        QJsonObject o{{"x", c.at.x()}, {"y", c.at.y()}};
        for (const auto& k : kKinds) {
            if (k.kind == c.kind) o["kind"] = QString::fromLatin1(k.name);
        }
        switch (c.kind) {
            case KeyControl::Kind::Stick:
                o["up"] = c.up;
                o["left"] = c.left;
                o["down"] = c.down;
                o["right"] = c.right;
                o["size"] = c.size;
                break;
            case KeyControl::Kind::Look:
                o["key"] = c.key;
                o["size"] = c.size;
                o["speed"] = c.speed;
                break;
            case KeyControl::Kind::Tap:
                o["key"] = c.key;
                break;
        }
        a.append(o);
    }
    return a;
}

KeyMapping KeyMapping::fromJson(const QJsonArray& a) {
    KeyMapping m;
    for (const QJsonValue& v : a) {
        const QJsonObject o = v.toObject();
        KeyControl c;
        const QString kind = o["kind"].toString();
        auto k = std::find_if(std::begin(kKinds), std::end(kKinds),
                              [&](const auto& k) { return kind == QLatin1String(k.name); });
        if (k == std::end(kKinds)) continue;
        c.kind = k->kind;
        c.at = {part(o["x"], 0.5, 0, 1), part(o["y"], 0.5, 0, 1)};
        const auto key = [&](const char* name) {
            const int n = o[QLatin1String(name)].toInt();
            return validKey(n) ? n : 0;
        };
        c.key = key("key");
        c.up = key("up");
        c.left = key("left");
        c.down = key("down");
        c.right = key("right");
        c.size = part(o["size"], c.size, 0.02, 0.5);
        c.speed = part(o["speed"], c.speed, 0.1, 10);
        m.controls.append(c);
    }
    return m;
}

QString keyName(int k) {
    static const char* const kRow1 = "1234567890-=";
    static const char* const kRow2 = "QWERTYUIOP[]";
    static const char* const kRow3 = "ASDFGHJKL;'`";
    static const char* const kRow4 = "\\ZXCVBNM,./";
    if (k >= 2 && k <= 13) return QString(QChar(kRow1[k - 2]));
    if (k >= 16 && k <= 27) return QString(QChar(kRow2[k - 16]));
    if (k >= 30 && k <= 41) return QString(QChar(kRow3[k - 30]));
    if (k >= 43 && k <= 53) return QString(QChar(kRow4[k - 43]));
    if (k >= 59 && k <= 68) return QStringLiteral("F%1").arg(k - 58);
    if (k >= 71 && k <= 83) {
        static const char* const kPad = "789-456+1230.";
        return QStringLiteral("小键盘") + QChar(kPad[k - 71]);
    }
    switch (k) {
        case 0: return {};
        case 1: return QStringLiteral("Esc");
        case 14: return QStringLiteral("退格");
        case 15: return QStringLiteral("Tab");
        case 28: return QStringLiteral("回车");
        case 29: return QStringLiteral("Ctrl");
        case 42: return QStringLiteral("Shift");
        case 54: return QStringLiteral("右Shift");
        case 55: return QStringLiteral("小键盘*");
        case 56: return QStringLiteral("Alt");
        case 57: return QStringLiteral("空格");
        case 58: return QStringLiteral("大写");
        case 87: return QStringLiteral("F11");
        case 88: return QStringLiteral("F12");
        case 96: return QStringLiteral("小键盘回车");
        case 97: return QStringLiteral("右Ctrl");
        case 98: return QStringLiteral("小键盘/");
        case 100: return QStringLiteral("右Alt");
        case 102: return QStringLiteral("Home");
        case 103: return QStringLiteral("↑");
        case 104: return QStringLiteral("PgUp");
        case 105: return QStringLiteral("←");
        case 106: return QStringLiteral("→");
        case 107: return QStringLiteral("End");
        case 108: return QStringLiteral("↓");
        case 109: return QStringLiteral("PgDn");
        case 110: return QStringLiteral("Ins");
        case 111: return QStringLiteral("Del");
        case buttons::kLeft: return QStringLiteral("左键");
        case buttons::kRight: return QStringLiteral("右键");
        case buttons::kMiddle: return QStringLiteral("中键");
        case buttons::kSide: return QStringLiteral("侧键1");
        case buttons::kExtra: return QStringLiteral("侧键2");
        default: return QStringLiteral("键%1").arg(k);
    }
}

}  // namespace avm
