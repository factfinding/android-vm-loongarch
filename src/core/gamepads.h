// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <memory>

namespace avm {

// A gamepad or joystick of this computer, as Linux describes it. Android gets a copy of it with the same
// numbers, so that it uses its own key layout for the model, as with a gamepad on a USB port of a phone.
struct GamepadInfo {
    struct Axis {
        int code = 0, value = 0, min = 0, max = 0, fuzz = 0, flat = 0, resolution = 0;
    };
    QString path;  // /dev/input/eventN
    QString name;
    int bus = 0, vendor = 0, product = 0, version = 0;
    QList<int> keys;
    QList<Axis> axes;

    // The parameters of gamepad.add, see docs/agent-protocol.md
    QJsonObject toJson(int id) const;
};

// Buttons of gamepads or joysticks, and no touch: a gamepad (keys and axes by their Linux numbers)
bool isGamepad(const QList<int>& keys, const QList<int>& axes);

// The gamepads and joysticks of this computer, also those that come later. They are read, not taken: the
// desktop sees them as well.
class Gamepads : public QObject {
    Q_OBJECT
public:
    explicit Gamepads(QObject* parent = nullptr);
    ~Gamepads() override;

    void start(const QString& directory = QStringLiteral("/dev/input"));
    QList<int> ids() const { return pads_.keys(); }
    // Null when there is no such gamepad
    const GamepadInfo* info(int id) const;
    // Devices that look like gamepads but cannot be opened, for want of permission
    int refused() const { return refused_.size(); }

signals:
    void added(int id);
    // What changed at once: type, code and value, again and again; only keys (EV_KEY) and axes (EV_ABS)
    void input(int id, const QList<int>& events);
    void removed(int id);

private:
    struct Pad;
    void scan();
    void read(Pad* pad);
    void remove(int id);

    QString directory_;
    QFileSystemWatcher watcher_;
    QTimer later_;  // the desktop gives permission a moment after the device appears
    QMap<int, std::shared_ptr<Pad>> pads_;
    QStringList refused_;
    int nextId_ = 1;
};

}  // namespace avm
