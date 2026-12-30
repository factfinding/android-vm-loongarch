// SPDX-License-Identifier: GPL-3.0-or-later
#include "gamepads.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSocketNotifier>
#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace avm {

namespace {

constexpr int kLongBits = sizeof(unsigned long) * 8;

bool has(const unsigned long* bits, int n) { return bits[n / kLongBits] >> (n % kLongBits) & 1; }

// The numbers of the bits that are set, below count
template <int count>
QList<int> bitList(int fd, int type) {
    unsigned long bits[(count + kLongBits - 1) / kLongBits] = {};
    if (ioctl(fd, EVIOCGBIT(type, sizeof(bits)), bits) < 0) return {};
    QList<int> list;
    for (int i = 0; i < count; i++) {
        if (has(bits, i)) list << i;
    }
    return list;
}

}  // namespace

QJsonObject GamepadInfo::toJson(int id) const {
    QJsonArray k, a;
    for (int key : keys) k << key;
    for (const Axis& x : axes) a << QJsonArray{x.code, x.value, x.min, x.max, x.fuzz, x.flat, x.resolution};
    return {{"pad", id}, {"name", name}, {"bus", bus}, {"vendor", vendor}, {"product", product},
            {"version", version}, {"keys", k}, {"axes", a}};
}

bool isGamepad(const QList<int>& keys, const QList<int>& axes) {
    bool pad = false, stick = false;
    for (int k : keys) {
        if (k == BTN_TOUCH || k == BTN_TOOL_FINGER) return false;  // touch pads, also those on gamepads
        pad |= k >= BTN_GAMEPAD && k <= BTN_THUMBR;
        stick |= k >= BTN_JOYSTICK && k <= BTN_DEAD;
    }
    return pad || (stick && axes.contains(ABS_X) && axes.contains(ABS_Y));
}

struct Gamepads::Pad {
    int id = 0;
    int fd = -1;
    GamepadInfo info;
    std::unique_ptr<QSocketNotifier> notifier;
    QList<int> pending;
    bool dropped = false;

    ~Pad() {
        notifier.reset();
        if (fd >= 0) ::close(fd);
    }
};

Gamepads::Gamepads(QObject* parent) : QObject(parent) {
    later_.setSingleShot(true);
    later_.setInterval(1500);
    connect(&later_, &QTimer::timeout, this, &Gamepads::scan);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        scan();
        later_.start();
    });
}

Gamepads::~Gamepads() = default;

void Gamepads::start(const QString& directory) {
    directory_ = directory;
    watcher_.addPath(directory);
    scan();
}

const GamepadInfo* Gamepads::info(int id) const {
    auto it = pads_.find(id);
    return it == pads_.end() ? nullptr : &(*it)->info;
}

void Gamepads::scan() {
    QStringList open;
    for (const auto& p : std::as_const(pads_)) open << p->info.path;
    refused_.clear();
    const QStringList names = QDir(directory_).entryList({QStringLiteral("event*")}, QDir::System);
    for (const QString& name : names) {
        const QString path = directory_ + u'/' + name;
        if (open.contains(path)) continue;
        int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            // Gamepads are not readable before the desktop has given them to the user; others never are.
            if (errno == EACCES) refused_ << path;
            continue;
        }
        auto pad = std::make_shared<Pad>();
        pad->fd = fd;
        GamepadInfo& i = pad->info;
        i.path = path;
        i.keys = bitList<KEY_CNT>(fd, EV_KEY);
        const QList<int> axes = bitList<ABS_CNT>(fd, EV_ABS);
        if (!isGamepad(i.keys, axes)) continue;  // closes it
        char text[256] = {};
        if (ioctl(fd, EVIOCGNAME(sizeof(text) - 1), text) >= 0) i.name = QString::fromUtf8(text).trimmed();
        input_id ids{};
        if (ioctl(fd, EVIOCGID, &ids) >= 0) {
            i.bus = ids.bustype;
            i.vendor = ids.vendor;
            i.product = ids.product;
            i.version = ids.version;
        }
        for (int code : axes) {
            input_absinfo a{};
            if (ioctl(fd, EVIOCGABS(code), &a) < 0) continue;
            i.axes.append({code, a.value, a.minimum, a.maximum, a.fuzz, a.flat, a.resolution});
        }
        pad->id = nextId_++;
        pad->notifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
        Pad* p = pad.get();
        connect(pad->notifier.get(), &QSocketNotifier::activated, this, [this, p] { read(p); });
        pads_.insert(pad->id, pad);
        emit added(pad->id);
    }
    // A device that went away and was refused before
    refused_.removeIf([](const QString& p) { return !QFile::exists(p); });
}

void Gamepads::read(Pad* pad) {
    input_event events[64];
    for (;;) {
        const ssize_t n = ::read(pad->fd, events, sizeof(events));
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) return;
            remove(pad->id);  // ENODEV: unplugged
            return;
        }
        if (n == 0) return;
        for (ssize_t k = 0; k < n / ssize_t(sizeof(input_event)); k++) {
            const input_event& e = events[k];
            if (e.type == EV_SYN && e.code == SYN_DROPPED) {
                pad->dropped = true;
                pad->pending.clear();
            } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
                if (pad->dropped) {
                    // Events were lost: the whole state instead
                    pad->dropped = false;
                    pad->pending.clear();
                    unsigned long down[(KEY_CNT + kLongBits - 1) / kLongBits] = {};
                    ioctl(pad->fd, EVIOCGKEY(sizeof(down)), down);
                    for (int key : std::as_const(pad->info.keys)) pad->pending << EV_KEY << key << int(has(down, key));
                    for (const GamepadInfo::Axis& x : std::as_const(pad->info.axes)) {
                        input_absinfo a{};
                        if (ioctl(pad->fd, EVIOCGABS(x.code), &a) >= 0) pad->pending << EV_ABS << x.code << a.value;
                    }
                }
                if (!pad->pending.isEmpty()) emit input(pad->id, std::exchange(pad->pending, {}));
            } else if (!pad->dropped && ((e.type == EV_KEY && e.value != 2) || e.type == EV_ABS)) {
                pad->pending << e.type << e.code << e.value;
            }
        }
    }
}

void Gamepads::remove(int id) {
    auto pad = pads_.take(id);
    if (!pad) return;
    pad->notifier->setEnabled(false);
    // Read() may be in the notifier's signal: it goes later.
    QTimer::singleShot(0, this, [pad] {});
    emit removed(id);
}

}  // namespace avm
