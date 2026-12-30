// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QPointF>
#include <QSizeF>
#include <functional>

#include "displayclient.h"

namespace avm {

// Turns the mouse and the wheel into fingers on Android's touch screen. Positions are in pixels of that screen.
//
// The pointer is finger 0. The wheel drags a second finger, and with Ctrl it moves two fingers apart or together:
// smoothly, and they rest before they leave, so that Android does not fling the page.
class TouchInput {
public:
    using Send = std::function<void(DisplayClient::Touch, int slot, QPointF position)>;

    explicit TouchInput(Send send) : send_(std::move(send)) {}

    void setScreen(const QSizeF& size) { screen_ = size; }

    void press(QPointF p);
    void move(QPointF p);
    void release();
    // notches: one step of an ordinary wheel is 1; up is positive.
    void wheel(QPointF p, double notches, bool zoom);

    // Fingers of a real touch screen; id is the system's number of the finger.
    void finger(DisplayClient::Touch kind, int id, QPointF p);

    // Fingers that something else places, as the key mapping. place() gives the finger's slot, or -1 when every
    // slot is taken; cancel() lifts these fingers too.
    int place(QPointF p);
    void shift(int slot, QPointF p);
    void lift(int slot);

    // Time has passed. True while a movement goes on: call again after kTickMs.
    bool tick(int ms);
    // Every finger leaves, for instance because the window lost the focus.
    void cancel();
    static constexpr int kTickMs = 8;

private:
    enum class Gesture { None, Drag, Zoom };

    void endGesture();
    void beginGesture(Gesture g, QPointF p);
    QPointF finger1() const;
    QPointF finger2() const;
    QPointF clamped(QPointF p) const;
    bool hasRoom(double next) const;
    int freeSlot() const;

    Send send_;
    QSizeF screen_;
    bool pressed_ = false;
    QPointF pointer_;

    Gesture gesture_ = Gesture::None;
    QPointF origin_;
    double value_ = 0;   // Drag: how far the finger is from the origin. Zoom: half the distance of the fingers.
    double remaining_ = 0;
    int resting_ = 0;

    QHash<int, int> slots_;  // real fingers
    QHash<int, QPointF> placed_;  // slots of place(), where their fingers are
};

}  // namespace avm
