// SPDX-License-Identifier: GPL-3.0-or-later
#include <QTest>

#include "keymap.h"
#include "touchinput.h"

using namespace avm;
using Touch = DisplayClient::Touch;

class TouchTest : public QObject {
    Q_OBJECT

    struct Event {
        Touch kind;
        int slot;
        QPointF p;
    };
    QList<Event> events_;
    QHash<int, QPointF> down_;
    TouchInput input_{[this](Touch k, int slot, QPointF p) {
        // What every touch screen guarantees
        if (k == Touch::Begin) QVERIFY(!down_.contains(slot));
        else QVERIFY(down_.contains(slot));
        if (k == Touch::Begin || k == Touch::Update) {
            QVERIFY(QRectF(0, 0, 1920, 1080).contains(p));
            down_[slot] = p;
        } else {
            down_.remove(slot);
        }
        events_.append({k, slot, p});
    }};

    int finish() {
        int ms = 0;
        while (input_.tick(TouchInput::kTickMs) && ms < 5000) ms += TouchInput::kTickMs;
        return ms;
    }
    int count(Touch k) const {
        return int(std::count_if(events_.begin(), events_.end(), [k](const Event& e) { return e.kind == k; }));
    }

private slots:
    void init() {
        input_.cancel();
        input_.setScreen({1920, 1080});
        events_.clear();
        down_.clear();
    }
    void cleanup() { QVERIFY(down_.isEmpty()); }

    void pointer() {
        input_.move({5, 5});  // not pressed
        QCOMPARE(events_.size(), 0);
        input_.press({100, 200});
        input_.move({110, 200});
        input_.move({110, 200});  // nothing new
        input_.move({-50, 2000});  // stays on the screen
        input_.release();
        input_.release();
        QCOMPARE(events_.size(), 4);
        QCOMPARE(events_[2].p, QPointF(0, 1079));
    }

    void wheelDrags() {
        input_.wheel({960, 540}, -1, false);
        const int ms = finish();
        QVERIFY2(ms > 100 && ms < 400, qPrintable(QString::number(ms)));
        QCOMPARE(count(Touch::Begin), 1);
        QCOMPARE(events_.last().kind, Touch::End);
        // Down on the wheel: the finger goes up by a tenth of the height, always in the same direction.
        QCOMPARE(qRound(events_.first().p.y() - events_.last().p.y()), 108);
        for (qsizetype i = 1; i < events_.size(); i++) QVERIFY(events_[i].p.y() <= events_[i - 1].p.y());
    }

    void longScrollsBeginAgain() {
        for (int i = 0; i < 20; i++) input_.wheel({960, 300}, -1, false);
        finish();
        double moved = 0;
        QPointF last;
        for (const Event& e : events_) {
            if (e.kind == Touch::Update) moved += last.y() - e.p.y();
            last = e.p;
        }
        QCOMPARE(qRound(moved), 20 * 108);
        QVERIFY(count(Touch::Begin) > 1);
        QCOMPARE(count(Touch::Begin), count(Touch::End));
    }

    void wheelTurnsAround() {
        input_.wheel({960, 540}, -10, false);
        input_.tick(8);
        input_.wheel({960, 540}, 1, false);
        finish();
        QVERIFY(events_.last().p.y() > events_.first().p.y() - 300);
    }

    void zoom() {
        for (double direction : {1.0, -1.0}) {
            events_.clear();
            input_.wheel({960, 540}, direction, true);
            QCOMPARE(down_.size(), 2);
            const double before = QLineF(down_[1], down_[2]).length();
            double after = before;
            while (input_.tick(8)) {
                if (down_.size() == 2) after = QLineF(down_[1], down_[2]).length();
            }
            QCOMPARE(qRound(after - before), qRound(direction * 108));
        }
        // Far out it goes on with new fingers.
        for (int i = 0; i < 30; i++) input_.wheel({100, 100}, 1, true);
        finish();
        for (int i = 0; i < 30; i++) input_.wheel({1900, 1000}, -1, true);
        finish();
    }

    void pressEndsTheWheel() {
        input_.wheel({960, 540}, 3, false);
        input_.tick(8);
        input_.press({10, 10});
        QCOMPARE(down_.size(), 1);
        input_.wheel({960, 540}, 3, false);  // not while the button is down
        QVERIFY(!input_.tick(8));
        input_.release();
    }

    void fingers() {
        for (int i = 0; i < 12; i++) input_.finger(Touch::Begin, 100 + i, {double(i), 5});
        QCOMPARE(down_.size(), 7);  // QEMU has ten, three belong to the mouse
        input_.finger(Touch::End, 101, {1, 5});
        input_.finger(Touch::Begin, 200, {50, 5});
        QCOMPARE(down_.size(), 7);
        input_.finger(Touch::Update, 111, {9, 9});  // had no place
        input_.cancel();
        QCOMPARE(down_.size(), 0);
    }

    void noScreen() {
        TouchInput t([](Touch, int, QPointF) { QFAIL("no screen, no finger"); });
        t.wheel({1, 1}, 1, false);
        QVERIFY(!t.tick(8));
    }

    void keys() {
        QCOMPARE(qnumFromLinux(30), 30);      // a
        QCOMPARE(qnumFromLinux(103), 0xc8);   // up
        QCOMPARE(qnumFromLinux(158), 0xea);   // back
        QCOMPARE(qnumFromLinux(84), 0);
        QCOMPARE(qnumFromLinux(-8), 0);
        QCOMPARE(qnumFromLinux(5000), 0);
    }
};

QTEST_GUILESS_MAIN(TouchTest)
#include "touch_test.moc"
