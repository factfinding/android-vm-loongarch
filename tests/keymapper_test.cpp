// SPDX-License-Identifier: GPL-3.0-or-later
#include <QJsonDocument>
#include <QLineF>
#include <QTest>

#include "keymapper.h"
#include "touchinput.h"

using namespace avm;
using Touch = DisplayClient::Touch;

namespace {
constexpr int kW = 17, kA = 30, kS = 31, kD = 32, kJ = 36, kGrave = 41, kEsc = 1, kQ = 16;
}

class KeyMapperTest : public QObject {
    Q_OBJECT

    QHash<int, QPointF> down_;
    int begins_ = 0;
    TouchInput touch_{[this](Touch k, int slot, QPointF p) {
        if (k == Touch::Begin) {
            QVERIFY(!down_.contains(slot));
            begins_++;
        } else {
            QVERIFY(down_.contains(slot));
        }
        if (k == Touch::Begin || k == Touch::Update)
            down_[slot] = p;
        else
            down_.remove(slot);
    }};
    KeyMapper mapper_{{[this](QPointF p) { return touch_.place(p); },
                       [this](int slot, QPointF p) { touch_.shift(slot, p); },
                       [this](int slot) { touch_.lift(slot); }}};
    QList<bool> aiming_;

    static KeyMapping mapping() {
        KeyMapping m;
        KeyControl tap;
        tap.at = {0.9, 0.8};
        tap.key = kJ;
        KeyControl fire = tap;
        fire.at = {0.8, 0.6};
        fire.key = buttons::kLeft;
        KeyControl stick;
        stick.kind = KeyControl::Kind::Stick;
        stick.at = {0.2, 0.7};
        stick.up = kW, stick.left = kA, stick.down = kS, stick.right = kD;
        stick.size = 0.1;
        KeyControl look;
        look.kind = KeyControl::Kind::Look;
        look.at = {0.6, 0.4};
        look.key = kGrave;
        look.size = 0.2;
        look.speed = 2;
        m.controls = {tap, fire, stick, look};
        return m;
    }
    QPointF only() const {
        if (down_.size() != 1) return {-1, -1};
        return down_.begin().value();
    }

private slots:
    void init() {
        mapper_.cancel();
        touch_.cancel();
        down_.clear();
        begins_ = 0;
        aiming_.clear();
        touch_.setScreen({1000, 500});
        mapper_.setScreen({1000, 500});
        mapper_.setMapping(mapping());
        mapper_.aimingChanged = [this](bool a) { aiming_.append(a); };
    }
    void cleanup() {
        mapper_.aimingChanged = nullptr;
        mapper_.cancel();
        QVERIFY(down_.isEmpty());
    }

    void json() {
        const KeyMapping m = mapping();
        const QByteArray text = QJsonDocument(m.toJson()).toJson();
        QCOMPARE(KeyMapping::fromJson(QJsonDocument::fromJson(text).array()), m);
        // Unknown kinds go, values outside their ranges come back into them.
        const auto odd = KeyMapping::fromJson(QJsonDocument::fromJson(
            R"([{"kind":"swipe"},{"kind":"tap","x":7,"y":-1,"key":99999},{"kind":"look","size":3,"speed":0}])").array());
        QCOMPARE(odd.controls.size(), 2);
        QCOMPARE(odd.controls[0].at, QPointF(1, 0));
        QCOMPARE(odd.controls[0].key, 0);
        QCOMPARE(odd.controls[1].size, 0.5);
        QCOMPARE(odd.controls[1].speed, 0.1);
        QCOMPARE(keyName(kW), QStringLiteral("W"));
        QCOMPARE(keyName(57), QStringLiteral("空格"));
        QCOMPARE(keyName(buttons::kLeft), QStringLiteral("左键"));
    }

    void tap() {
        QVERIFY(mapper_.key(kJ, true));
        QCOMPARE(only(), QPointF(900, 400));
        QVERIFY(mapper_.key(kJ, true));  // still down
        QCOMPARE(begins_, 1);
        QVERIFY(mapper_.key(kJ, false));
        QVERIFY(down_.isEmpty());
        // Other keys go to Android, also when they come up.
        QVERIFY(!mapper_.key(kQ, true));
        QVERIFY(!mapper_.key(kQ, false));
        QVERIFY(!mapper_.key(kJ, false));
    }

    void finish() {
        for (int i = 0; i < 100 && mapper_.tick(KeyMapper::kTickMs); i++) {}
    }

    void stick() {
        QVERIFY(mapper_.key(kW, true));
        QCOMPARE(down_.size(), 1);
        QVERIFY(only().y() > 300 && only().y() < 350);  // on its way, in steps
        finish();
        QCOMPARE(only(), QPointF(200, 300));  // up by a tenth of the height
        QVERIFY(mapper_.key(kD, true));
        finish();
        const QPointF p = only();
        QCOMPARE(qRound(QLineF(QPointF(200, 350), p).length()), 50);  // diagonal, as far
        QVERIFY(p.x() > 200 && p.y() < 350);
        QCOMPARE(begins_, 1);  // the same finger
        QVERIFY(mapper_.key(kW, false));
        finish();
        QCOMPARE(only(), QPointF(250, 350));
        QVERIFY(mapper_.key(kA, true));  // left and right: no direction
        QVERIFY(down_.isEmpty());
        mapper_.key(kA, false);
        mapper_.key(kD, false);
    }

    void fingersTogether() {
        mapper_.key(kW, true);
        mapper_.key(kJ, true);
        touch_.finger(Touch::Begin, 1, {10, 10});  // a real finger as well
        QCOMPARE(down_.size(), 3);
        QCOMPARE(QSet<int>(down_.keyBegin(), down_.keyEnd()).size(), 3);
        touch_.finger(Touch::End, 1, {10, 10});
        mapper_.key(kW, false);
        mapper_.key(kJ, false);
    }

    void aim() {
        QVERIFY(!mapper_.button(buttons::kLeft, true));  // the mouse touches as before
        QVERIFY(!mapper_.button(buttons::kLeft, false));
        QVERIFY(mapper_.key(kGrave, true));
        QVERIFY(mapper_.isAiming());
        QVERIFY(mapper_.key(kGrave, false));
        mapper_.look({10, 0});
        QCOMPARE(only(), QPointF(620, 200));  // twice as fast
        mapper_.look({0, 5});
        QCOMPARE(only(), QPointF(620, 210));
        // A hundred pixels of room: then the finger begins in the middle again.
        mapper_.look({30, 0});
        QCOMPARE(only(), QPointF(680, 210));
        mapper_.look({20, 0});
        QCOMPARE(begins_, 2);
        QCOMPARE(only(), QPointF(640, 200));
        // Buttons belong to the mapping now.
        QVERIFY(mapper_.button(buttons::kLeft, true));
        QCOMPARE(down_.size(), 2);
        QVERIFY(!mapper_.button(buttons::kRight, true));
        // A resting finger leaves.
        int ms = 0;
        while (mapper_.tick(KeyMapper::kTickMs)) ms += KeyMapper::kTickMs;
        QVERIFY(ms >= KeyMapper::kLookRestMs - KeyMapper::kTickMs);
        QCOMPARE(down_.size(), 1);
        // Esc ends aiming and gives the button's finger back.
        QVERIFY(mapper_.key(kEsc, true));
        QVERIFY(!mapper_.isAiming());
        QVERIFY(down_.isEmpty());
        QVERIFY(mapper_.key(kEsc, false));
        QVERIFY(!mapper_.button(buttons::kLeft, false));
        QCOMPARE(aiming_, QList<bool>({true, false}));
        QVERIFY(!mapper_.key(kEsc, true));  // Android's again
    }

    // A mapped right button taps also without aiming (it would be Back); an unmapped one is not the mapping's.
    void mappedRightButtonWithoutAiming() {
        KeyMapping m = mapping();
        KeyControl scope;
        scope.at = {0.5, 0.5};
        scope.key = buttons::kRight;
        m.controls.append(scope);
        mapper_.setMapping(m);
        QVERIFY(!mapper_.isAiming());
        QVERIFY(mapper_.button(buttons::kRight, true));
        QCOMPARE(only(), QPointF(500, 250));
        QVERIFY(mapper_.button(buttons::kRight, false));
        QVERIFY(down_.isEmpty());
        QVERIFY(!mapper_.button(buttons::kMiddle, true));
        QVERIFY(!mapper_.button(buttons::kLeft, true));  // the left one still touches
        mapper_.setMapping(mapping());
    }

    void newMappingLifts() {
        mapper_.key(kJ, true);
        mapper_.setMapping({});
        QVERIFY(down_.isEmpty());
        QVERIFY(!mapper_.key(kJ, false));
        QVERIFY(!mapper_.key(kGrave, true));
        QVERIFY(!mapper_.canAim());
    }
};

QTEST_GUILESS_MAIN(KeyMapperTest)
#include "keymapper_test.moc"
