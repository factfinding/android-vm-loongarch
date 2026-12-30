// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPointF>
#include <QPointer>
#include <QWindow>
#include <functional>
#include <memory>

namespace avm {

// Holds the mouse pointer in a window and says how far the mouse moves, for aiming in games.
//
// On Wayland the compositor holds the pointer (pointer-constraints and relative-pointer). Elsewhere the pointer
// jumps back to the middle of the window after it has moved; pointerAt() gets the positions of the pointer.
class PointerLock {
public:
    using Moved = std::function<void(QPointF delta)>;
    explicit PointerLock(Moved moved);
    ~PointerLock();
    Q_DISABLE_COPY_MOVE(PointerLock)

    // middle: global position where the pointer jumps back to
    void lock(QWindow* window, QPoint middle);
    void unlock();
    bool isLocked() const { return window_; }

    // Where the pointer is now, in global coordinates, from a mouse event while locked
    void pointerAt(QPointF global);

private:
    struct Wayland;
    Moved moved_;
    QPointer<QWindow> window_;
    QPoint middle_;
    QPointF last_;
    bool haveLast_ = false;
    std::unique_ptr<Wayland> wayland_;
};

}  // namespace avm
