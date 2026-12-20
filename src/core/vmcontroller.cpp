// SPDX-License-Identifier: GPL-3.0-or-later
#include "vmcontroller.h"

#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <utility>

namespace avm {

namespace {

constexpr int kStopTimeoutMs = 60000;
constexpr int kKillTimeoutMs = 5000;

#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif
#ifndef SYS_pidfd_send_signal
#define SYS_pidfd_send_signal 424
#endif

}  // namespace

VmController::VmController(const Paths& paths, QObject* parent) : QObject(parent), paths_(paths) {
    retry_.setInterval(50);
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &VmController::connectQmp);
    stopTimer_.setSingleShot(true);

    connect(&qmp_, &QmpClient::failed, this, [this] {
        // QEMU has not made its socket yet. When it dies instead, onExit() ends this.
        if (state_ == State::Starting) retry_.start();
    });
    connect(&qmp_, &QmpClient::ready, this, [this] {
        agent_.connectTo(paths_.agentSocket());
        setState(State::Running);
    });
    connect(&qmp_, &QmpClient::event, this, [this](const QString& name, const QJsonObject& data) {
        if (name == QStringLiteral("SHUTDOWN")) shutdownReason_ = data["reason"].toString();
        if (name == QStringLiteral("RESET")) {
            shutdownReason_.clear();
            // Android starts again, but the port to its service stays connected.
            agent_.restarted();
        }
    });
}

VmController::~VmController() {
    if (pidfd_ >= 0) close(pidfd_);
}

void VmController::setState(State s) {
    if (state_ == s) return;
    state_ = s;
    emit stateChanged();
}

void VmController::start(QemuConfig config) {
    if (state_ != State::Stopped) return;
    config_ = std::move(config);
    shutdownReason_.clear();
    killed_ = false;
    setState(State::Starting);
    if (!paths_.create()) {
        fail(QStringLiteral("不能创建数据目录 ") + paths_.data);
        return;
    }
    if (!QFileInfo(paths_.qemu()).isExecutable()) {
        fail(QStringLiteral("找不到 ") + paths_.qemu());
        return;
    }
    makeDisks([this] { launch(); });
}

// Empty disks; Android formats them at its first start.
void VmController::makeDisks(std::function<void()> then) {
    const struct {
        const QString& file;
        QString size;
    } disks[] = {{config_.metadata, QStringLiteral("64M")},
                 {config_.data, QStringLiteral("%1G").arg(config_.settings.dataDiskGb)}};
    for (const auto& d : disks) {
        if (d.file.isEmpty() || QFileInfo::exists(d.file)) continue;
        // Under another name first, so that a disk with its name is always a complete one.
        const QString part = d.file + QStringLiteral(".part"), file = d.file;
        diskTool_ = new QProcess(this);
        diskTool_->setProcessChannelMode(QProcess::MergedChannels);
        connect(diskTool_, &QProcess::finished, this, [this, part, file, then](int code, QProcess::ExitStatus) {
            QProcess* p = std::exchange(diskTool_, nullptr);
            p->deleteLater();
            if (code != 0 || !QFile::rename(part, file))
                fail(QStringLiteral("不能创建虚拟硬盘：") + QString::fromLocal8Bit(p->readAll()).trimmed());
            else
                makeDisks(then);
        });
        connect(diskTool_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart) return;
            std::exchange(diskTool_, nullptr)->deleteLater();
            fail(QStringLiteral("找不到 ") + paths_.qemuImg());
        });
        diskTool_->start(paths_.qemuImg(), {QStringLiteral("create"), QStringLiteral("-q"), QStringLiteral("-f"),
                                            QStringLiteral("qcow2"), part, d.size});
        return;
    }
    then();
}

void VmController::launch() {
    config_.qmpSocket = paths_.qmpSocket();
    config_.agentSocket = paths_.agentSocket();
    config_.serialLog = paths_.serialLog();
    config_.pidFile = paths_.pidFile();
    for (const QString& f : {config_.qmpSocket, config_.agentSocket, config_.pidFile}) QFile::remove(f);

    QProcess p;
    p.setProgram(paths_.qemu());
    p.setArguments(qemuArguments(config_));
    p.setWorkingDirectory(paths_.vm());
    // virglrenderer looks for it where it was built.
    const QString renderServer = QFileInfo(paths_.qemu()).path() + QStringLiteral("/../libexec/virgl_render_server");
    if (QFileInfo(renderServer).isExecutable()) {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        e.insert(QStringLiteral("RENDER_SERVER_EXEC_PATH"), QDir::cleanPath(renderServer));
        p.setProcessEnvironment(e);
    }
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(paths_.qemuLog());
    qint64 pid = 0;
    if (!p.startDetached(&pid) || !watch(pid)) {
        fail(QStringLiteral("QEMU 没有启动：") + (p.errorString().isEmpty() ? logTail() : p.errorString()));
        return;
    }
    connectQmp();
}

bool VmController::watch(qint64 pid) {
    pidfd_ = int(syscall(SYS_pidfd_open, pid_t(pid), 0));
    if (pidfd_ < 0) return false;
    exitNotifier_ = std::make_unique<QSocketNotifier>(pidfd_, QSocketNotifier::Read);
    connect(exitNotifier_.get(), &QSocketNotifier::activated, this, &VmController::onExit);
    return true;
}

bool VmController::attach() {
    if (state_ != State::Stopped) return false;
    QFile f(paths_.pidFile());
    if (!f.open(QIODevice::ReadOnly)) return false;
    const qint64 pid = f.readAll().trimmed().toLongLong();
    if (pid <= 0) return false;
    // The number may belong to another program by now.
    QFile cmdline(QStringLiteral("/proc/%1/cmdline").arg(pid));
    if (!cmdline.open(QIODevice::ReadOnly) || !cmdline.readAll().contains(QFile::encodeName(paths_.qmpSocket())))
        return false;
    if (!watch(pid)) return false;
    shutdownReason_.clear();
    killed_ = false;
    setState(State::Starting);
    connectQmp();
    return true;
}

void VmController::connectQmp() {
    if (state_ == State::Starting && pidfd_ >= 0) qmp_.connectTo(paths_.qmpSocket());
}

QString VmController::logTail() const {
    QFile f(paths_.qemuLog());
    if (!f.open(QIODevice::ReadOnly)) return {};
    if (f.size() > 2000) f.seek(f.size() - 2000);
    const QStringList lines = QString::fromLocal8Bit(f.readAll()).trimmed().split(u'\n');
    return lines.mid(qMax(qsizetype(0), lines.size() - 5)).join(u'\n');
}

void VmController::onExit() {
    exitNotifier_->setEnabled(false);
    exitNotifier_.release()->deleteLater();  // this is its own signal
    close(std::exchange(pidfd_, -1));
    retry_.stop();
    stopTimer_.stop();
    const bool wasStarting = state_ == State::Starting;
    // The last events may still be in the socket; QEMU writes SHUTDOWN before it ends.
    qmp_.drain();
    qmp_.close();
    agent_.close();
    QFile::remove(paths_.pidFile());
    setState(State::Stopped);
    if (killed_) return;
    if (wasStarting)
        emit failed(QStringLiteral("虚拟机没有启动：\n") + logTail());
    else if (shutdownReason_.isEmpty())
        emit failed(QStringLiteral("虚拟机意外退出：\n") + logTail());
    else if (shutdownReason_ == QStringLiteral("guest-panic"))
        emit failed(QStringLiteral("安卓系统崩溃了，日志在 ") + paths_.serialLog());
}

void VmController::fail(const QString& error) {
    setState(State::Stopped);
    emit failed(error);
}

void VmController::stop() {
    if (state_ != State::Running) return;
    if (!agent_.isOnline()) {
        emit stopRefused(QStringLiteral("安卓还没有准备好，不能正常关机"));
        return;
    }
    setState(State::Stopping);
    stopTimer_.disconnect(this);
    connect(&stopTimer_, &QTimer::timeout, this, [this] {
        setState(State::Running);
        emit stopRefused(QStringLiteral("安卓没有在规定时间内关机"));
    });
    stopTimer_.start(kStopTimeoutMs);
    agent_.call(QStringLiteral("power"), {{"action", "shutdown"}});
}

void VmController::reboot() {
    if (state_ == State::Running) agent_.call(QStringLiteral("power"), {{"action", "reboot"}});
}

void VmController::kill() {
    if (diskTool_) {
        diskTool_->disconnect(this);
        diskTool_->kill();
        std::exchange(diskTool_, nullptr)->deleteLater();
        setState(State::Stopped);
        return;
    }
    if (pidfd_ < 0) return;
    killed_ = true;
    setState(State::Stopping);
    qmp_.execute(QStringLiteral("quit"));
    stopTimer_.disconnect(this);
    connect(&stopTimer_, &QTimer::timeout, this, [this] {
        if (pidfd_ >= 0) syscall(SYS_pidfd_send_signal, pidfd_, SIGKILL, nullptr, 0);
    });
    stopTimer_.start(kKillTimeoutMs);
}

void VmController::openDisplay(std::function<void(int, const QString&)> done) {
    int s[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s) != 0) {
        done(-1, QString::fromLocal8Bit(strerror(errno)));
        return;
    }
    const QString name = QStringLiteral("display%1").arg(++displays_);
    const int ours = s[0];
    qmp_.execute(QStringLiteral("getfd"), {{"fdname", name}}, {}, s[1]);
    close(s[1]);
    qmp_.execute(QStringLiteral("add_client"), {{"protocol", "@dbus-display"}, {"fdname", name}},
                 [ours, done](const QJsonValue&, const QString& error) {
                     if (error.isEmpty()) {
                         done(ours, {});
                     } else {
                         close(ours);
                         done(-1, error);
                     }
                 });
}

QString VmController::pulseSocket() {
    QString server = qEnvironmentVariable("PULSE_SERVER");
    if (server.startsWith(QStringLiteral("unix:"))) server.remove(0, 5);
    if (server.isEmpty())
        server = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(getuid())) +
                 QStringLiteral("/pulse/native");
    return QFileInfo::exists(server) ? server : QString();
}

}  // namespace avm
