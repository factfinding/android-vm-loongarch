// SPDX-License-Identifier: GPL-3.0-or-later
#include "touchinput.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace avm {

namespace {

using Touch = DisplayClient::Touch;

// Parts of the screen's height
constexpr double kDragPerNotch = 0.10;
constexpr double kZoomPerNotch = 0.05;
constexpr double kZoomStart = 0.12;  // half the distance of the two fingers at the beginning
constexpr double kZoomLeast = 0.04;
// Android's own gestures begin at the edges.
constexpr double kEdge = 0.06;

constexpr int kRestMs = 80;
// Each tick does this part of what is left, and at least this many pixels.
constexpr double kEase = 0.25;
constexpr double kLeastStep = 2;

constexpr int kPointerSlot = 0, kGestureSlot1 = 1, kGestureSlot2 = 2, kFirstFingerSlot = 3, kSlots = 10;

}  // namespace

QPointF TouchInput::clamped(QPointF p) const {
    return {std::clamp(p.x(), 0.0, std::max(0.0, screen_.width() - 1)),
            std::clamp(p.y(), 0.0, std::max(0.0, screen_.height() - 1))};
}

void TouchInput::press(QPointF p) {
    if (pressed_) return;
    endGesture();
    pressed_ = true;
    pointer_ = clamped(p);
    send_(Touch::Begin, kPointerSlot, pointer_);
}

void TouchInput::move(QPointF p) {
    if (!pressed_) return;
    p = clamped(p);
    if (p == pointer_) return;
    pointer_ = p;
    send_(Touch::Update, kPointerSlot, pointer_);
}

void TouchInput::release() {
    if (!pressed_) return;
    pressed_ = false;
    send_(Touch::End, kPointerSlot, pointer_);
}

QPointF TouchInput::finger1() const {
    if (gesture_ == Gesture::Drag) return origin_ + QPointF(0, value_);
    return origin_ - QPointF(value_, 0);
}

QPointF TouchInput::finger2() const { return origin_ + QPointF(value_, 0); }

bool TouchInput::hasRoom(double next) const {
    const double edge = screen_.height() * kEdge;
    if (gesture_ == Gesture::Drag) {
        const double y = origin_.y() + next;
        return y >= edge && y <= screen_.height() - edge;
    }
    return next >= screen_.height() * kZoomLeast && origin_.x() - next >= edge &&
           origin_.x() + next <= screen_.width() - edge;
}

void TouchInput::beginGesture(Gesture g, QPointF p) {
    gesture_ = g;
    resting_ = 0;
    const double edge = screen_.height() * kEdge;
    const auto inside = [edge](double v, double size, double margin) {
        return std::clamp(v, margin, std::max(margin, size - margin));
    };
    if (g == Gesture::Drag) {
        value_ = 0;
        origin_ = {inside(p.x(), screen_.width(), edge), inside(p.y(), screen_.height(), edge)};
        send_(Touch::Begin, kGestureSlot1, finger1());
    } else {
        // Fingers that come together need room between them, and the others room around them.
        value_ = screen_.height() * (remaining_ < 0 ? kZoomStart * 2 : kZoomStart);
        origin_ = {inside(p.x(), screen_.width(), edge + value_), inside(p.y(), screen_.height(), edge)};
        send_(Touch::Begin, kGestureSlot1, finger1());
        send_(Touch::Begin, kGestureSlot2, finger2());
    }
}

void TouchInput::endGesture() {
    const Gesture g = std::exchange(gesture_, Gesture::None);
    if (g == Gesture::None) return;
    gesture_ = g;  // for the positions
    const QPointF a = finger1(), b = finger2();
    gesture_ = Gesture::None;
    send_(Touch::End, kGestureSlot1, a);
    if (g == Gesture::Zoom) send_(Touch::End, kGestureSlot2, b);
    remaining_ = 0;
}

void TouchInput::wheel(QPointF p, double notches, bool zoom) {
    if (pressed_ || screen_.isEmpty() || notches == 0) return;
    const Gesture g = zoom ? Gesture::Zoom : Gesture::Drag;
    if (gesture_ != g) endGesture();
    const double step = notches * screen_.height() * (zoom ? kZoomPerNotch : kDragPerNotch);
    // The other direction starts at once.
    if (remaining_ * step < 0) remaining_ = 0;
    remaining_ += step;
    if (gesture_ == Gesture::None) {
        const double r = remaining_;
        beginGesture(g, p);
        remaining_ = r;
    }
    resting_ = 0;
}

bool TouchInput::tick(int ms) {
    if (gesture_ == Gesture::None) return false;
    if (remaining_ == 0) {
        resting_ += ms;
        if (resting_ >= kRestMs) endGesture();
        return gesture_ != Gesture::None;
    }
    const double part = 1 - std::pow(1 - kEase, double(ms) / kTickMs);
    const double size = std::min(std::abs(remaining_), std::max(kLeastStep, std::abs(remaining_) * part));
    const double step = std::copysign(size, remaining_);
    if (!hasRoom(value_ + step)) {
        // Lift the fingers and begin again where they have room for the rest.
        const Gesture g = gesture_;
        const double rest = remaining_;
        QPointF p = origin_;
        endGesture();
        remaining_ = rest;
        if (g == Gesture::Drag) p.setY(rest > 0 ? 0 : screen_.height());  // beginGesture() moves it inside
        beginGesture(g, p);
        remaining_ = rest;
        if (!hasRoom(value_ + step)) endGesture();  // a screen without any room
        return gesture_ != Gesture::None;
    }
    value_ += step;
    remaining_ -= step;
    send_(Touch::Update, kGestureSlot1, finger1());
    if (gesture_ == Gesture::Zoom) send_(Touch::Update, kGestureSlot2, finger2());
    return true;
}

void TouchInput::finger(Touch kind, int id, QPointF p) {
    p = clamped(p);
    auto it = slots_.find(id);
    if (kind == Touch::Begin) {
        if (it != slots_.end()) return;
        endGesture();
        const int slot = freeSlot();
        if (slot < 0) return;
        slots_.insert(id, slot);
        send_(kind, slot, p);
        return;
    }
    if (it == slots_.end()) return;
    send_(kind, *it, p);
    if (kind != Touch::Update) slots_.erase(it);
}

int TouchInput::freeSlot() const {
    const QList<int> used = slots_.values();
    for (int slot = kFirstFingerSlot; slot < kSlots; slot++) {
        if (!used.contains(slot) && !placed_.contains(slot)) return slot;
    }
    return -1;
}

int TouchInput::place(QPointF p) {
    const int slot = freeSlot();
    if (slot < 0 || screen_.isEmpty()) return -1;
    endGesture();
    p = clamped(p);
    placed_.insert(slot, p);
    send_(Touch::Begin, slot, p);
    return slot;
}

void TouchInput::shift(int slot, QPointF p) {
    auto it = placed_.find(slot);
    if (it == placed_.end()) return;
    p = clamped(p);
    if (p == *it) return;
    *it = p;
    send_(Touch::Update, slot, p);
}

void TouchInput::lift(int slot) {
    if (auto it = placed_.find(slot); it != placed_.end()) {
        const QPointF p = *it;
        placed_.erase(it);
        send_(Touch::End, slot, p);
    }
}

void TouchInput::cancel() {
    endGesture();
    release();
    for (int slot : std::exchange(slots_, {})) send_(Touch::Cancel, slot, {});
    for (int slot : std::exchange(placed_, {}).keys()) send_(Touch::Cancel, slot, {});
}

}  // namespace avm
