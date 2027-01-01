// SPDX-License-Identifier: GPL-3.0-or-later
#include "keymapper.h"

#include <QLineF>
#include <utility>

namespace avm {

namespace {
constexpr int kEsc = 1;
bool isButton(int k) { return k >= buttons::kLeft && k <= buttons::kExtra; }
}  // namespace

void KeyMapper::setMapping(const KeyMapping& m) {
    if (m == mapping_) return;
    cancel();
    mapping_ = m;
}

void KeyMapper::setScreen(const QSizeF& size) {
    if (size == screen_) return;
    cancel();
    screen_ = size;
}

const KeyControl* KeyMapper::lookControl() const {
    for (const KeyControl& c : mapping_.controls) {
        if (c.kind == KeyControl::Kind::Look) return &c;
    }
    return nullptr;
}

bool KeyMapper::canAim() const { return lookControl() && !screen_.isEmpty(); }

bool KeyMapper::key(int k, bool down) {
    if (isButton(k)) return false;
    return button(k, down);
}

// Keys and buttons alike
bool KeyMapper::button(int k, bool down) {
    if (!k) return false;
    const QList<KeyControl>& cs = mapping_.controls;
    if (!down) {
        if (!down_.remove(k)) return false;
        for (qsizetype i = 0; i < cs.size(); i++) {
            const KeyControl& c = cs[i];
            if (c.kind == KeyControl::Kind::Tap && c.key == k) {
                if (auto it = taps_.find(int(i)); it != taps_.end()) {
                    fingers_.lift(*it);
                    taps_.erase(it);
                }
            } else if (c.kind == KeyControl::Kind::Stick) {
                updateStick(int(i));
            }
        }
        return true;
    }
    if (down_.contains(k)) return true;
    if (aiming_ && k == kEsc) {
        down_.insert(k);
        setAiming(false);
        return true;
    }
    if (const KeyControl* look = lookControl(); look && look->key == k && !screen_.isEmpty()) {
        down_.insert(k);
        setAiming(!aiming_);
        return true;
    }
    // The left button touches where the mouse is until the mouse belongs to the mapping. The
    // others have no use of their own there (the right one is Back), so a mapped one always taps.
    if (k == buttons::kLeft && !aiming_) return false;
    bool mapped = false;
    for (qsizetype i = 0; i < cs.size(); i++) {
        const KeyControl& c = cs[i];
        if (c.kind == KeyControl::Kind::Tap && c.key == k) {
            mapped = true;
            if (taps_.contains(int(i)) || screen_.isEmpty()) continue;
            if (const int slot = fingers_.place(pixels(c.at)); slot >= 0) taps_.insert(int(i), slot);
        } else if (c.kind == KeyControl::Kind::Stick && (c.up == k || c.left == k || c.down == k || c.right == k)) {
            mapped = true;
        }
    }
    if (!mapped) return false;
    down_.insert(k);
    for (qsizetype i = 0; i < cs.size(); i++) {
        if (cs[i].kind == KeyControl::Kind::Stick) updateStick(int(i));
    }
    return true;
}

void KeyMapper::updateStick(int index) {
    const KeyControl& c = mapping_.controls[index];
    const auto held = [this](int k) { return k && down_.contains(k) ? 1.0 : 0.0; };
    QPointF direction(held(c.right) - held(c.left), held(c.down) - held(c.up));
    auto it = sticks_.find(index);
    if (direction.isNull() || screen_.isEmpty()) {
        if (it != sticks_.end()) {
            fingers_.lift(it->slot);
            sticks_.erase(it);
        }
        return;
    }
    direction /= QLineF(QPointF(), direction).length();
    const QPointF middle = pixels(c.at);
    if (it == sticks_.end()) {
        const int slot = fingers_.place(middle);
        if (slot < 0) return;
        it = sticks_.insert(index, {slot, middle, middle});
    }
    it->target = middle + direction * c.size * screen_.height();
    moveStick(index, *it);
}

bool KeyMapper::moveStick(int index, StickFinger& f) {
    if (f.at == f.target) return false;
    QLineF way(f.at, f.target);
    const double step = kStickStep * mapping_.controls[index].size * screen_.height();
    if (way.length() > step) way.setLength(step);
    f.at = way.p2();
    fingers_.shift(f.slot, f.at);
    return f.at != f.target;
}

void KeyMapper::look(QPointF delta) {
    const KeyControl* c = lookControl();
    if (!aiming_ || !c || delta.isNull()) return;
    const QPointF middle = pixels(c->at);
    const double room = c->size * screen_.height();
    QPointF next = (lookSlot_ >= 0 ? lookAt_ : middle) + delta * c->speed;
    if (lookSlot_ >= 0 && QLineF(middle, next).length() > room) {
        // Out of room: the finger leaves and comes down in the middle again.
        liftLook();
        next = middle + delta * c->speed;
    }
    if (lookSlot_ < 0) {
        lookSlot_ = fingers_.place(middle);
        if (lookSlot_ < 0) return;
        lookAt_ = middle;
        if (QLineF(middle, next).length() > room) {
            QLineF l(middle, next);
            l.setLength(room);
            next = l.p2();
        }
    }
    fingers_.shift(lookSlot_, next);
    lookAt_ = next;
    lookRest_ = 0;
}

void KeyMapper::liftLook() {
    if (lookSlot_ >= 0) fingers_.lift(std::exchange(lookSlot_, -1));
    lookRest_ = 0;
}

bool KeyMapper::tick(int ms) {
    bool moving = false;
    for (auto it = sticks_.begin(); it != sticks_.end(); ++it) moving |= moveStick(it.key(), *it);
    if (lookSlot_ >= 0) {
        lookRest_ += ms;
        if (lookRest_ >= kLookRestMs) liftLook();
    }
    return moving || lookSlot_ >= 0;
}

void KeyMapper::setAiming(bool aiming) {
    if (aiming && !canAim()) return;
    if (aiming == aiming_) return;
    aiming_ = aiming;
    if (!aiming) {
        liftLook();
        // Buttons that are down give their fingers back.
        for (int k : QSet<int>(down_)) {
            if (isButton(k)) button(k, false);
        }
    }
    if (aimingChanged) aimingChanged(aiming);
}

void KeyMapper::cancel() {
    for (int slot : std::exchange(taps_, {})) fingers_.lift(slot);
    for (const StickFinger& f : std::exchange(sticks_, {})) fingers_.lift(f.slot);
    down_.clear();
    setAiming(false);
    liftLook();
}

}  // namespace avm
