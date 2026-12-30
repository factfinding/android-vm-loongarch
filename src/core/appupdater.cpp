// SPDX-License-Identifier: GPL-3.0-or-later
#include "appupdater.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QNetworkReply>
#include <QProcess>
#include <QThread>
#include <cerrno>
#include <csignal>

namespace avm {

namespace {

constexpr char kMarker[] = "/.avm-update";  // in P.new: its version
constexpr int kStartTimeoutMs = 60000;

QString program(const Paths& p) { return QDir::cleanPath(p.program); }
QString updates(const Paths& p) { return p.data + QStringLiteral("/updates"); }
QString startedFile(const Paths& p) { return updates(p) + QStringLiteral("/started"); }
QString skipFile(const Paths& p) { return updates(p) + QStringLiteral("/skip"); }

QString readFile(const QString& name) {
    QFile f(name);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

bool writeFile(const QString& name, const QString& text) {
    QFile f(name);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text.toUtf8()) >= 0;
}

bool alive(qint64 pid) { return pid > 0 && (::kill(pid_t(pid), 0) == 0 || errno == EPERM); }

}  // namespace

AppUpdater::AppUpdater(const Paths& paths, QObject* parent) : QObject(parent), paths_(paths) {
    network_.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    network_.setTransferTimeout(60000);
}

AppUpdater::~AppUpdater() {
    if (reply_) reply_->abort();
    if (tar_) tar_->kill();
}

void AppUpdater::setState(State s, const QString& error) {
    state_ = s;
    error_ = error;
    emit changed();
}

QString AppUpdater::downloadFile() const {
    return updates(paths_) + QStringLiteral("/android-vm-%1.tar.xz").arg(program_.version);
}

void AppUpdater::offer(const ImageManifest::Program& p) {
    if (p.version.isEmpty() || compareVersions(p.version, QStringLiteral(AVM_VERSION)) <= 0) return;
    if (readFile(skipFile(paths_)) == p.version) return;  // it did not start here
    if ((state_ == State::Downloading || state_ == State::Ready) && version_ == p.version) return;
    version_ = p.version;
    progress_ = 0;
    if (staged(paths_) == p.version) {
        setState(State::Ready);
        return;
    }
    // P.new and P.old are beside the program.
    const QFileInfo here(program(paths_));
    if (!here.isWritable() || !QFileInfo(here.path()).isWritable() || !QFileInfo::exists(here.filePath() + "/bin")) {
        setState(State::Manual);
        return;
    }
    program_ = p;
    download();
}

void AppUpdater::download() {
    QDir().mkpath(updates(paths_));
    // Downloaded before, for instance when the unpacking was interrupted
    if (QFile f(downloadFile()); f.size() == program_.size && f.open(QIODevice::ReadOnly)) {
        QCryptographicHash h(QCryptographicHash::Sha256);
        h.addData(&f);
        if (h.result().toHex() == program_.sha256) {
            unpack();
            return;
        }
    }
    file_ = std::make_unique<QFile>(downloadFile() + QStringLiteral(".part"));
    if (!file_->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setState(State::Failed, file_->errorString());
        return;
    }
    hash_ = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    setState(State::Downloading);
    QNetworkReply* r = network_.get(QNetworkRequest(program_.url));
    reply_ = r;
    connect(r, &QNetworkReply::readyRead, this, [this, r] {
        const QByteArray data = r->readAll();
        hash_->addData(data);
        if (file_->write(data) != data.size()) r->abort();
        progress_ = program_.size > 0 ? double(file_->size()) / double(program_.size) : 0;
        emit changed();
    });
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        const QString part = file_->fileName();
        const qint64 size = file_->size();
        file_.reset();
        if (r->error() != QNetworkReply::NoError) {
            QFile::remove(part);
            setState(State::Failed, QStringLiteral("下载新版本失败：") + r->errorString());
            return;
        }
        if (size != program_.size || hash_->result().toHex() != program_.sha256) {
            QFile::remove(part);
            setState(State::Failed, QStringLiteral("下载的新版本不完整，下次再试"));
            return;
        }
        QFile::remove(downloadFile());
        if (!QFile::rename(part, downloadFile())) {
            setState(State::Failed, QStringLiteral("不能保存新版本"));
            return;
        }
        unpack();
    });
}

void AppUpdater::unpack() {
    const QString here = program(paths_);
    const QString temp = QFileInfo(here).path() + QStringLiteral("/.android-vm-unpack");
    QDir(temp).removeRecursively();
    if (!QDir().mkpath(temp)) {
        setState(State::Manual);
        return;
    }
    setState(State::Downloading);
    auto* tar = new QProcess(this);
    tar_ = tar;
    tar->setProcessChannelMode(QProcess::MergedChannels);
    connect(tar, &QProcess::finished, this, [this, tar, here, temp](int code, QProcess::ExitStatus status) {
        tar->deleteLater();
        const QString output = QString::fromLocal8Bit(tar->readAll()).trimmed();
        const QStringList top = QDir(temp).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        const QString unpacked = top.size() == 1 ? temp + u'/' + top.first() : QString();
        if (status != QProcess::NormalExit || code != 0 || unpacked.isEmpty() ||
            !QFileInfo(unpacked + QStringLiteral("/bin/avm")).isExecutable()) {
            QDir(temp).removeRecursively();
            setState(State::Failed, QStringLiteral("解压新版本失败：") + output.right(200));
            return;
        }
        const QString staging = here + QStringLiteral(".new");
        QDir(staging).removeRecursively();
        if (!QDir().rename(unpacked, staging) || !writeFile(staging + kMarker, version_)) {
            QDir(temp).removeRecursively();
            setState(State::Failed, QStringLiteral("不能把新版本放到程序旁边"));
            return;
        }
        QDir(temp).removeRecursively();
        QFile::remove(downloadFile());
        progress_ = 1;
        setState(State::Ready);
    });
    connect(tar, &QProcess::errorOccurred, this, [this, tar, temp](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        tar->deleteLater();
        QDir(temp).removeRecursively();
        setState(State::Manual);  // no tar: the user unpacks it
    });
    tar->start(QStringLiteral("tar"), {QStringLiteral("-xJf"), downloadFile(), QStringLiteral("-C"), temp});
}

QString AppUpdater::staged(const Paths& paths) {
    const QString staging = program(paths) + QStringLiteral(".new");
    if (!QFileInfo(staging + QStringLiteral("/bin/avm")).isExecutable()) return {};
    return readFile(staging + kMarker);
}

bool AppUpdater::vmRunning(const Paths& paths) {
    const qint64 pid = readFile(paths.pidFile()).toLongLong();
    if (pid <= 0) return false;
    QFile cmdline(QStringLiteral("/proc/%1/cmdline").arg(pid));
    return cmdline.open(QIODevice::ReadOnly) && cmdline.readAll().contains(QFile::encodeName(paths.qmpSocket()));
}

void AppUpdater::confirmStarted(const Paths& paths) {
    if (QDir().mkpath(updates(paths))) writeFile(startedFile(paths), QStringLiteral(AVM_VERSION));
}

bool AppUpdater::applyStaged(const Paths& paths, const QStringList& arguments, QString* failure) {
    const QString version = staged(paths);
    if (version.isEmpty() || vmRunning(paths)) return false;
    const QString here = program(paths), staging = here + QStringLiteral(".new"), old = here + QStringLiteral(".old");
    // A running program keeps its files when its directory gets another name.
    QDir(old).removeRecursively();
    if (!QDir().rename(here, old)) return false;
    if (!QDir().rename(staging, here)) {
        QDir().rename(old, here);
        return false;
    }
    QFile::remove(here + kMarker);
    QDir().mkpath(updates(paths));
    QFile::remove(startedFile(paths));
    qint64 pid = 0;
    bool started = QProcess::startDetached(here + QStringLiteral("/bin/avm"), arguments, {}, &pid);
    QElapsedTimer t;
    t.start();
    while (started && !QFile::exists(startedFile(paths))) {
        if (!alive(pid) || t.elapsed() > kStartTimeoutMs) {
            started = false;
            break;
        }
        QThread::msleep(100);
    }
    if (started) return true;
    if (alive(pid)) ::kill(pid_t(pid), SIGKILL);
    // The old version comes back, and the new one is not tried again.
    const QString bad = here + QStringLiteral(".bad");
    QDir(bad).removeRecursively();
    QDir().rename(here, bad);
    QDir().rename(old, here);
    QDir(bad).removeRecursively();
    writeFile(skipFile(paths), version);
    if (failure) *failure = QStringLiteral("新版本 %1 没有启动起来，现在用的还是旧版本").arg(version);
    return false;
}

}  // namespace avm
