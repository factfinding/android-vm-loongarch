// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QPointF>
#include <QSet>
#include <QSizeF>
#include <functional>

#include "keymapping.h"

namespace avm {

// Keys and the mouse as fingers on Android's screen, after a KeyMapping. Positions are in pixels of that screen.
class KeyMapper {
public:
    // Where the fingers come from, see TouchInput::place()
    struct Fingers {
        std::function<int(QPointF)> place;
        std::function<void(int slot, QPointF)> shift;
        std::function<void(int slot)> lift;
    };

    explicit KeyMapper(Fingers fingers) : fingers_(std::move(fingers)) {}

    // Lifts every finger and ends aiming.
    void setMapping(const KeyMapping& m);
    const KeyMapping& mapping() const { return mapping_; }
    void setScreen(const QSizeF& size);

    // A key went down or up. True when it belongs to the mapping: then it must not go to Android. A key that went
    // down before the mapping knew it comes up to Android as well.
    bool key(int linuxKey, bool down);
    // A mouse button (buttons::kLeft ...); the left one only while aiming. True when the mapping has it.
    bool button(int linuxButton, bool down);
    // The mouse moved by so many pixels while aiming.
    void look(QPointF delta);

    // The mouse drags the view: the pointer belongs to the mapping. Esc or the key of the Look control ends it.
    bool isAiming() const { return aiming_; }
    bool canAim() const;
    void setAiming(bool aiming);
    std::function<void(bool)> aimingChanged;

    // Time has passed. True while a finger moves or the view finger rests on the screen: call again after kTickMs.
    bool tick(int ms);
    static constexpr int kTickMs = 16;
    // A stick finger goes this part of the stick's size in a tick: Android takes a jump for a tap.
    static constexpr double kStickStep = 0.34;
    // A finger of the view that the mouse has not moved for so long leaves the screen.
    static constexpr int kLookRestMs = 300;

    // Every finger leaves; aiming ends.
    void cancel();

private:
    struct StickFinger {
        int slot;
        QPointF at, target;
    };

    QPointF pixels(QPointF at) const { return {at.x() * screen_.width(), at.y() * screen_.height()}; }
    void updateStick(int index);
    // True while it has not arrived
    bool moveStick(int index, StickFinger& f);
    void liftLook();
    const KeyControl* lookControl() const;

    Fingers fingers_;
    KeyMapping mapping_;
    QSizeF screen_;
    QHash<int, int> taps_;      // index of the control -> slot
    QHash<int, StickFinger> sticks_;  // index of the control
    QSet<int> down_;            // keys and buttons that went down to the mapping
    bool aiming_ = false;
    int lookSlot_ = -1;
    QPointF lookAt_;
    int lookRest_ = 0;
};

}  // namespace avm
