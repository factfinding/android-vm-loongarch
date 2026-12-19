// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QSize>
#include <memory>

#include "frame.h"

namespace avm {

// The picture and the input of the virtual machine, over QEMU's D-Bus display. There is no message bus: the
// socket goes to QEMU, and QEMU gets a second one for the picture.
//
// A thread of its own receives the picture, so that QEMU never waits for the user interface.
class DisplayClient : public QObject {
    Q_OBJECT
public:
    explicit DisplayClient(QObject* parent = nullptr);
    ~DisplayClient() override;

    // Takes the socket. opened() or closed() follows.
    void open(int fd);
    void close();
    bool isOpen() const;

    // Any thread: the newest picture
    Frame frame() const;
    // Any thread: the picture is on the screen. QEMU draws the next one after that, so Android draws at the
    // rate of the screen. When nobody says it, for instance because the window is hidden, QEMU goes on after
    // kShowTimeoutMs.
    void frameShown(quint64 serial);
    static constexpr int kShowTimeoutMs = 100;

    enum class Touch { Begin = 0, Update = 1, End = 2, Cancel = 3 };
    // x and y in pixels of Android's screen
    void touch(Touch kind, int slot, double x, double y);
    // A key number of QEMU, see keymap.h
    void key(int qnum, bool down);

signals:
    void opened();
    void closed(const QString& error);
    void frameChanged();
    void sizeChanged(const QSize& size);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

}  // namespace avm
