// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonArray>
#include <QList>
#include <QPointF>
#include <QString>

namespace avm {

// Mouse buttons have Linux's numbers too, so that a control takes either.
namespace buttons {
inline constexpr int kLeft = 0x110, kRight = 0x111, kMiddle = 0x112, kSide = 0x113, kExtra = 0x114;
}  // namespace buttons

// One thing on an application's screen that keys touch. Places are parts of the screen as it is shown, from 0 to
// 1; sizes are parts of its height.
struct KeyControl {
    enum class Kind {
        Tap,    // a finger on `at` while `key` is down
        Stick,  // a finger on `at` that four keys push by `size`
        Look,   // `key` turns aiming on and off; then the mouse drags a finger around `at`, at most by `size`
    };
    Kind kind = Kind::Tap;
    QPointF at{0.5, 0.5};
    int key = 0;
    int up = 0, left = 0, down = 0, right = 0;
    double size = 0.1;
    double speed = 1.0;  // Look: pixels of Android's screen for one pixel of the mouse

    bool operator==(const KeyControl&) const = default;
};

// The controls of one application
struct KeyMapping {
    QList<KeyControl> controls;

    bool isEmpty() const { return controls.isEmpty(); }
    QJsonArray toJson() const;
    // Leaves out what it does not understand.
    static KeyMapping fromJson(const QJsonArray& a);

    bool operator==(const KeyMapping&) const = default;
};

// A short name of a key or mouse button for the screen, as "W", "空格" or "左键"
QString keyName(int linuxKey);

}  // namespace avm
