// SPDX-License-Identifier: GPL-3.0-or-later
#include "pointerlock.h"

#include <QCursor>
#include <QGuiApplication>
#include <QLineF>
#include <qpa/qplatformnativeinterface.h>
#include <wayland-client.h>

#include <cstring>

#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"

namespace avm {

namespace {

// The compositor's objects for it, or null ones: they live as long as the program.
struct Globals {
    zwp_pointer_constraints_v1* constraints = nullptr;
    zwp_relative_pointer_manager_v1* relative = nullptr;
};

void onGlobal(void* data, wl_registry* registry, uint32_t name, const char* interface, uint32_t) {
    auto* g = static_cast<Globals*>(data);
    if (!strcmp(interface, zwp_pointer_constraints_v1_interface.name)) {
        g->constraints = static_cast<zwp_pointer_constraints_v1*>(
            wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1));
    } else if (!strcmp(interface, zwp_relative_pointer_manager_v1_interface.name)) {
        g->relative = static_cast<zwp_relative_pointer_manager_v1*>(
            wl_registry_bind(registry, name, &zwp_relative_pointer_manager_v1_interface, 1));
    }
}
void onGlobalRemove(void*, wl_registry*, uint32_t) {}
constexpr wl_registry_listener kRegistry{onGlobal, onGlobalRemove};

const Globals& globals() {
    static const Globals g = [] {
        Globals g;
        auto* app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        if (!app || !app->display()) return g;
        // On a queue of its own: Qt reads and dispatches the others.
        wl_display* display = app->display();
        wl_event_queue* queue = wl_display_create_queue(display);
        auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
        wl_registry* registry = wl_display_get_registry(wrapper);
        wl_registry_add_listener(registry, &kRegistry, &g);
        wl_display_roundtrip_queue(display, queue);
        // What comes from them goes to the queue that Qt dispatches, on the main thread.
        if (g.constraints) wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(g.constraints), nullptr);
        if (g.relative) wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(g.relative), nullptr);
        wl_registry_destroy(registry);
        wl_proxy_wrapper_destroy(wrapper);
        wl_event_queue_destroy(queue);
        return g;
    }();
    return g;
}

}  // namespace

struct PointerLock::Wayland {
    zwp_locked_pointer_v1* locked = nullptr;
    zwp_relative_pointer_v1* relative = nullptr;
    Moved* moved = nullptr;

    static void onMotion(void* data, zwp_relative_pointer_v1*, uint32_t, uint32_t, wl_fixed_t, wl_fixed_t,
                         wl_fixed_t dx, wl_fixed_t dy) {
        // Without the acceleration of the desktop, as games want it
        (*static_cast<Wayland*>(data)->moved)(QPointF(wl_fixed_to_double(dx), wl_fixed_to_double(dy)));
    }
    static constexpr zwp_relative_pointer_v1_listener kListener{onMotion};

    ~Wayland() {
        if (relative) zwp_relative_pointer_v1_destroy(relative);
        if (locked) zwp_locked_pointer_v1_destroy(locked);
    }
};

PointerLock::PointerLock(Moved moved) : moved_(std::move(moved)) {}

PointerLock::~PointerLock() { unlock(); }

void PointerLock::lock(QWindow* window, QPoint middle) {
    unlock();
    if (!window) return;
    window_ = window;
    middle_ = middle;
    haveLast_ = false;
    auto* app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    const Globals& g = globals();
    if (app && app->pointer() && g.constraints && g.relative) {
        auto* surface = static_cast<wl_surface*>(
            QGuiApplication::platformNativeInterface()->nativeResourceForWindow("surface", window));
        if (surface) {
            wayland_ = std::make_unique<Wayland>();
            wayland_->moved = &moved_;
            wayland_->locked = zwp_pointer_constraints_v1_lock_pointer(
                g.constraints, surface, app->pointer(), nullptr, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
            wayland_->relative = zwp_relative_pointer_manager_v1_get_relative_pointer(g.relative, app->pointer());
            zwp_relative_pointer_v1_add_listener(wayland_->relative, &Wayland::kListener, wayland_.get());
            wl_display_flush(app->display());
            return;
        }
    }
    // X11 lets a program move the pointer; Wayland without the protocols does not, and then the pointer stops at
    // the edges.
    QCursor::setPos(middle_);
}

void PointerLock::unlock() {
    if (!window_) return;
    wayland_.reset();
    if (auto* app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) wl_display_flush(app->display());
    window_ = nullptr;
}

void PointerLock::pointerAt(QPointF global) {
    if (!window_ || wayland_) return;
    if (!haveLast_) {
        last_ = global;
        haveLast_ = true;
        return;
    }
    const QPointF delta = global - last_;
    last_ = global;
    if (!delta.isNull()) moved_(delta);
    if (QLineF(global, middle_).length() > 100) {
        QCursor::setPos(middle_);
        last_ = middle_;
    }
}

}  // namespace avm
