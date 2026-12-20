// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <functional>
#include <memory>

#include "agentclient.h"
#include "paths.h"
#include "qemuargs.h"
#include "qmpclient.h"

class QProcess;

namespace avm {

// Starts, watches and ends the virtual machine. QEMU is not a child of the program: it goes on when the program
// ends or crashes, and the next start of the program finds it again.
class VmController : public QObject {
    Q_OBJECT
public:
    enum class State {
        Stopped,
        Starting,  // until QEMU answers
        Running,   // Android is on its way up, or up: see agent()
        Stopping,
    };
    Q_ENUM(State)

    explicit VmController(const Paths& paths, QObject* parent = nullptr);
    ~VmController() override;

    State state() const { return state_; }
    AgentClient& agent() { return agent_; }
    const AgentClient& agent() const { return agent_; }
    const Paths& paths() const { return paths_; }

    // config needs what is particular to this start: settings, image files, GPU. The rest is filled in here.
    void start(QemuConfig config);
    // Takes over a virtual machine that is already running; false when there is none.
    bool attach();
    // Asks Android to shut down. stopRefused() when it cannot be asked or does not do it in time.
    void stop();
    void reboot();
    // Like pulling the plug
    void kill();

    // A connection for the picture and the input. fd belongs to the receiver; -1 with an error.
    void openDisplay(std::function<void(int fd, const QString& error)> done);

    // The socket of PulseAudio, or of PipeWire in its place. Empty when neither is there.
    static QString pulseSocket();

signals:
    void stateChanged();
    void failed(const QString& error);
    void stopRefused(const QString& reason);

private:
    void setState(State s);
    void makeDisks(std::function<void()> then);
    void launch();
    bool watch(qint64 pid);
    void connectQmp();
    void onExit();
    void fail(const QString& error);
    QString logTail() const;

    Paths paths_;
    QemuConfig config_;
    QmpClient qmp_;
    AgentClient agent_;
    QTimer retry_, stopTimer_;
    std::unique_ptr<QSocketNotifier> exitNotifier_;
    QProcess* diskTool_ = nullptr;
    QString shutdownReason_;
    State state_ = State::Stopped;
    int pidfd_ = -1;
    int displays_ = 0;
    bool killed_ = false;
};

}  // namespace avm
