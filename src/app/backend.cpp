// SPDX-License-Identifier: GPL-3.0-or-later
#include "backend.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <utility>

#include "appinfo.h"

namespace avm {

namespace {
constexpr int kMaxClipboard = 1024 * 1024;

QString gigabytes(qint64 bytes) {
    return QString::number(double(bytes) / (1 << 30), 'f', 2) + QStringLiteral(" GB");
}
}  // namespace

Backend* Backend::instance_ = nullptr;

Backend::Backend(const Paths& paths, QObject* parent)
    : QObject(parent),
      vm_(paths),
      images_(paths.images()),
      apps_(&vm_.agent(), paths.vm()),
      translation_(&vm_.agent(), &apps_, paths.translationFile()) {
    instance_ = this;
    facts_ = readHostFacts(paths.data);
    checks_ = checkHost(facts_);
    QString error;
    settings_ = loadSettings(paths.settingsFile(), VmSettings::forHost(facts_.cpus, facts_.memoryMb), &error);
    if (!error.isEmpty()) qWarning("%s", qPrintable(error));
    running_ = settings_;
    if (QFile f(paths.keyMappingsFile()); f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        keyMappings_ = o["apps"].toObject();
        keyHints_ = o["hints"].toBool(true);
    }

    displayRetry_.setSingleShot(true);
    displayRetry_.setInterval(500);
    connect(&displayRetry_, &QTimer::timeout, this, &Backend::openDisplay);

    connect(&vm_, &VmController::stateChanged, this, &Backend::onState);
    connect(&vm_, &VmController::failed, this, [this](const QString& e) {
        startAgain_ = false;
        pendingApp_.clear();
        emit message(e, true);
    });
    connect(&vm_, &VmController::stopRefused, this, [this](const QString& reason) {
        startAgain_ = false;
        emit stopRefused(reason);
    });
    connect(&vm_.agent(), &AgentClient::onlineChanged, this, &Backend::onOnline);
    connect(&vm_.agent(), &AgentClient::event, this, &Backend::onEvent);
    connect(&translation_, &Translation::message, this, &Backend::message);
    connect(&display_, &DisplayClient::opened, this, [this] { displayAttempts_ = 0; });
    connect(&display_, &DisplayClient::frameChanged, this, [this] {
        if (!screenReady_) updateScreenReady();
    });
    connect(&display_, &DisplayClient::closed, this, [this](const QString& e) {
        // QEMU ends the connection when it ends. Otherwise something went wrong, and a new one may work.
        if (vm_.state() != VmController::State::Running) return;
        if (++displayAttempts_ <= 5)
            displayRetry_.start();
        else
            emit message(QStringLiteral("画面断开了：") + e, true);
    });

    // Google's Play Protect asks about applications that it does not know.
    installTimer_.setSingleShot(true);
    installTimer_.setInterval(6000);
    connect(&installTimer_, &QTimer::timeout, this, [this] {
        if (!transferring_ || transfers_.isEmpty() || !transfers_.first().app) return;
        installSlow_ = true;
        emit transferChanged();
        emit showAndroid();
    });

    connect(&images_, &ImageStore::manifestReady, this, [this](const ImageManifest& m) {
        updater_.offer(m.program);
        const bool quiet = std::exchange(quietCheck_, false);
        const QString current = images_.currentVersion();
        // Without an image the setup page asks the user first.
        if (quiet && (current.isEmpty() || compareVersions(m.version, current) <= 0)) return;
        if (m.version == current) {
            setInstall(false, 1, {});
            emit message(QStringLiteral("安卓 %1 已经是最新的").arg(m.version), false);
            return;
        }
        imageBefore_ = current;
        setInstall(true, 0, QStringLiteral("正在下载安卓 %1（%2）").arg(m.version, gigabytes(m.totalSize())));
        images_.install(m);
    });
    connect(&images_, &ImageStore::progress, this, [this](qint64 done, qint64 total) {
        setInstall(true, total > 0 ? double(done) / double(total) : 0,
                   QStringLiteral("%1 / %2").arg(gigabytes(done), gigabytes(total)));
    });
    connect(&images_, &ImageStore::installed, this, [this](const QString& version) {
        setInstall(false, 1, {});
        emit imageChanged();
        // Older versions go; the one before stays, to go back to by hand.
        for (const QString& v : images_.versions()) {
            if (v != version && v != imageBefore_) images_.remove(v);
        }
        emit message(isActive() ? QStringLiteral("新的安卓 %1 已经下载好，下次启动安卓时使用").arg(version)
                                : QStringLiteral("安卓 %1 已经装好").arg(version),
                     false);
    });
    connect(&images_, &ImageStore::failed, this, [this](const QString& e) {
        // A check by itself, for instance without the internet, says nothing.
        if (std::exchange(quietCheck_, false)) return;
        setInstall(false, 0, {});
        emit message(e, true);
    });

    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &Backend::shareClipboard);

    // Updates of the program and of Android, a moment after the start
    if (QFile f(paths.data + QStringLiteral("/program.json")); f.open(QIODevice::ReadOnly))
        autoUpdate_ = QJsonDocument::fromJson(f.readAll()).object()["autoUpdate"].toBool(true);
    connect(&updater_, &AppUpdater::changed, this, &Backend::updateChanged);
    QTimer::singleShot(5000, this, [this] {
        if (!autoUpdate_ || !canDownload() || installing_ || images_.isBusy()) return;
        quietCheck_ = true;
        images_.fetchManifest(QUrl(qEnvironmentVariable("AVM_MANIFEST_URL", QString::fromLatin1(kManifestUrl))));
    });

    // Gamepads go to Android as they come, and their input with them.
    connect(&gamepads_, &Gamepads::added, this, [this](int id) {
        if (vm_.agent().isOnline()) addGamepad(id);
    });
    connect(&gamepads_, &Gamepads::input, this, [this](int id, const QList<int>& events) {
        if (!gamepadsInAndroid_.contains(id)) return;
        QJsonArray a;
        for (int v : events) a << v;
        vm_.agent().notify(QStringLiteral("gamepad.input"), {{"pad", id}, {"events", a}});
    });
    connect(&gamepads_, &Gamepads::removed, this, [this](int id) {
        if (gamepadsInAndroid_.remove(id)) vm_.agent().call(QStringLiteral("gamepad.remove"), {{"pad", id}});
    });
    gamepads_.start();

    // A virtual machine from an earlier start of the program. The settings that it has are not known; those in
    // the file are the best guess.
    vm_.attach();
}

Backend::~Backend() {
    vm_.disconnect(this);
    vm_.agent().disconnect(this);
    display_.disconnect(this);
    instance_ = nullptr;
}

Backend* Backend::create(QQmlEngine*, QJSEngine*) {
    Q_ASSERT(instance_);
    QJSEngine::setObjectOwnership(instance_, QJSEngine::CppOwnership);
    return instance_;
}

QString Backend::appName() const { return QString::fromUtf8(kAppName); }
QString Backend::appVersion() const { return QStringLiteral(AVM_VERSION); }

Backend::Phase Backend::phase() const {
    switch (vm_.state()) {
        case VmController::State::Stopped:
            return Off;
        case VmController::State::Starting:
            return Starting;
        case VmController::State::Running:
            return vm_.agent().isOnline() ? On : Booting;
        case VmController::State::Stopping:
            return Stopping;
    }
    return Off;
}

// The computer

QVariantList Backend::checks() const {
    QVariantList r;
    for (const CheckResult& c : checks_) {
        r.append(QVariantMap{{"id", c.id},
                             {"level", int(c.level)},
                             {"title", c.title},
                             {"detail", c.detail},
                             {"fixable", c.fixable}});
    }
    return r;
}

void Backend::recheck() {
    facts_ = readHostFacts(vm_.paths().data);
    checks_ = checkHost(facts_);
    emit checksChanged();
}

void Backend::grantKvm() {
    const QStringList command = grantKvmCommand(qEnvironmentVariable("USER"));
    auto* p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        recheck();
        // 126: the user has closed the window that asks for the password.
        if (code != 0 && code != 126) {
            emit message(
                QStringLiteral("授权没有成功：") + QString::fromLocal8Bit(p->readAllStandardError()).trimmed(), true);
        }
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        emit message(
            QStringLiteral("系统里没有 pkexec。请用管理员身份运行 usermod -aG kvm 用户名，然后重新登录"), true);
    });
    p->start(command.first(), command.mid(1));
}

// The Android image

bool Backend::canDownload() const {
    return kManifestUrl[0] != 0 || qEnvironmentVariableIsSet("AVM_MANIFEST_URL");
}

void Backend::setInstall(bool installing, double progress, const QString& text) {
    installing_ = installing;
    installProgress_ = progress;
    installText_ = text;
    emit installChanged();
}

void Backend::download() {
    if (installing_ || !canDownload()) return;
    setInstall(true, 0, QStringLiteral("正在查询最新版本"));
    images_.fetchManifest(QUrl(qEnvironmentVariable("AVM_MANIFEST_URL", QString::fromLatin1(kManifestUrl))));
}

void Backend::setAutoUpdate(bool on) {
    if (on == autoUpdate_) return;
    autoUpdate_ = on;
    QSaveFile f(vm_.paths().data + QStringLiteral("/program.json"));
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(QJsonObject{{"autoUpdate", on}}).toJson()) < 0 ||
        !f.commit())
        emit message(f.errorString(), true);
    emit updateChanged();
}

void Backend::restartForUpdate() {
    if (isActive()) {
        emit message(QStringLiteral("先关闭安卓，再重启程序"), true);
        return;
    }
    if (QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--restart")}))
        QCoreApplication::quit();
    else
        emit message(QStringLiteral("程序没有重新启动"), true);
}

void Backend::tellLater(const QString& text) {
    QTimer::singleShot(1000, this, [this, text] { emit message(text, true); });
}

void Backend::installDirectory(const QUrl& directory) {
    if (installing_) return;
    setInstall(true, 0, QStringLiteral("正在复制"));
    images_.installLocal(directory.toLocalFile(),
                         QStringLiteral("local-") + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
}

void Backend::cancelInstall() {
    images_.cancel();
    setInstall(false, 0, {});
}

// Power

void Backend::start() {
    if (vm_.state() != VmController::State::Stopped) return;
    recheck();
    const QString image = images_.currentDirectory();
    if (image.isEmpty() || !canRun()) {
        emit showHome();
        return;
    }
    QemuConfig c;
    c.settings = settings_;
    c.arch = QSysInfo::currentCpuArchitecture();
    c.kernel = image + QStringLiteral("/vmlinux.efi");
    c.ramdisk = image + QStringLiteral("/ramdisk.img");
    c.system = image + QStringLiteral("/system.img");
    c.vendor = image + QStringLiteral("/vendor.img");
    c.metadata = vm_.paths().vm() + QStringLiteral("/metadata.qcow2");
    c.data = vm_.paths().vm() + QStringLiteral("/data.qcow2");
    c.pulseSocket = VmController::pulseSocket();
    if (!facts_.gpus.isEmpty()) {
        c.renderNode = facts_.gpus.first().node;
        c.gpuDriver = facts_.gpus.first().driver;
        c.gpuMemoryInGuest = facts_.gpuMemoryInGuest;
    }
    vm_.paths().create();
    c.properties = androidProperties(settings_);
    running_ = settings_;
    vm_.start(c);
}

void Backend::stop() { vm_.stop(); }
void Backend::kill() { vm_.kill(); }
void Backend::reboot() { vm_.reboot(); }

void Backend::restart() {
    if (vm_.state() == VmController::State::Stopped) {
        start();
        return;
    }
    startAgain_ = true;
    vm_.stop();
}

void Backend::onState() {
    const auto state = vm_.state();
    if (state == VmController::State::Running && !display_.isOpen()) {
        displayAttempts_ = 0;
        openDisplay();
    }
    if (state == VmController::State::Stopped) {
        displayRetry_.stop();
        display_.close();
        foreground_.clear();
        foregroundPackage_.clear();
        emit foregroundChanged();
        emit keyMappingChanged();
        transfers_.clear();
        transferring_ = false;
        installTimer_.stop();
        emit transferChanged();
        // Later: the one who is told about the end now must not find it started again.
        if (std::exchange(startAgain_, false)) QTimer::singleShot(0, this, &Backend::start);
    }
    updateScreenReady();
    emit phaseChanged();
    emit restartNeededChanged();
}

void Backend::openDisplay() {
    if (vm_.state() != VmController::State::Running) return;
    vm_.openDisplay([this](int fd, const QString& error) {
        scanoutsBefore_ = 0;
        if (fd >= 0)
            display_.open(fd);
        else if (vm_.state() == VmController::State::Running)
            emit message(QStringLiteral("没有画面：") + error, true);
    });
}

void Backend::updateScreenReady() {
    const bool ready = phase() == On || phase() == Stopping ||
                       (phase() == Booting && display_.frame().scanouts >= scanoutsBefore_ + 2);
    if (ready == screenReady_) return;
    screenReady_ = ready;
    emit screenReadyChanged();
}

void Backend::onOnline() {
    // A new start: the old picture stays until QEMU shows its own, then comes Android's.
    if (!vm_.agent().isOnline()) scanoutsBefore_ = display_.frame().scanouts;
    updateScreenReady();
    emit phaseChanged();
    if (!vm_.agent().isOnline()) {
        setScreenRotation(0);
        setScreenOn(true);
        translation_.reset();
        return;
    }
    // Older images do not say.
    setScreenOn(vm_.agent().info()["screenOn"].toBool(true));
    translation_.sendOptions();
    clipboardText_.clear();
    shareClipboard();
    gamepadsInAndroid_.clear();
    for (int id : gamepads_.ids()) addGamepad(id);
    launchPending();
    nextTransfer();
}

void Backend::onEvent(const QString& name, const QJsonObject& params) {
    if (name == QStringLiteral("clipboard")) {
        const QString text = params["text"].toString();
        if (!settings_.clipboard || text.isEmpty() || text == clipboardText_) return;
        clipboardText_ = text;
        QGuiApplication::clipboard()->setText(text);
    } else if (name == QStringLiteral("foreground")) {
        foreground_ = params["label"].toString().simplified();
        const QString package = foreground_.isEmpty() ? QString() : params["package"].toString();
        const bool other = package != foregroundPackage_;
        foregroundPackage_ = package;
        emit foregroundChanged();
        if (other) emit keyMappingChanged();
    } else if (name == QStringLiteral("rotation")) {
        setScreenRotation(params["rotation"].toInt());
    } else if (name == QStringLiteral("screen")) {
        setScreenOn(params["on"].toBool(true));
    }
}

QVariantList Backend::keyMapping() const {
    if (foregroundPackage_.isEmpty()) return {};
    return keyMappings_[foregroundPackage_].toArray().toVariantList();
}

void Backend::setKeyMapping(const QVariantList& mapping) {
    if (foregroundPackage_.isEmpty()) return;
    const QJsonArray a = QJsonArray::fromVariantList(mapping);
    if (a.isEmpty())
        keyMappings_.remove(foregroundPackage_);
    else
        keyMappings_[foregroundPackage_] = a;
    saveKeyMappings();
    emit keyMappingChanged();
}

void Backend::setKeyHints(bool on) {
    if (on == keyHints_) return;
    keyHints_ = on;
    saveKeyMappings();
    emit keyMappingChanged();
}

void Backend::saveKeyMappings() {
    QSaveFile f(vm_.paths().keyMappingsFile());
    const QJsonObject o{{"hints", keyHints_}, {"apps", keyMappings_}};
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit())
        emit message(QStringLiteral("按键映射没有存好：") + f.errorString(), true);
}

void Backend::addGamepad(int id) {
    const GamepadInfo* info = gamepads_.info(id);
    if (!info) return;
    const QString name = info->name;
    vm_.agent().call(QStringLiteral("gamepad.add"), info->toJson(id), [this, id, name](const QJsonValue&, const QString& error) {
        if (error.isEmpty()) {
            // It may have gone meanwhile.
            if (gamepads_.info(id)) {
                gamepadsInAndroid_.insert(id);
                emit message(QStringLiteral("手柄已连接：") + name, false);
            } else {
                vm_.agent().call(QStringLiteral("gamepad.remove"), {{"pad", id}});
            }
        } else if (!std::exchange(toldNoGamepads_, true)) {
            emit message(QStringLiteral("安卓没有接上手柄：") + error, true);
        }
    });
}

void Backend::setScreenOn(bool on) {
    if (on == screenOn_) return;
    screenOn_ = on;
    emit screenOnChanged();
}

void Backend::wake() {
    if (vm_.agent().isOnline()) vm_.agent().call(QStringLiteral("key"), {{"key", "wakeup"}});
}

void Backend::setScreenRotation(int rotation) {
    if (rotation == screenRotation_) return;
    screenRotation_ = rotation;
    emit screenRotationChanged();
}

// Settings

void Backend::set(const QString& name, const QVariant& value) {
    QJsonObject o = settings_.toJson();
    if (!o.contains(name)) {
        qWarning("no setting %s", qPrintable(name));
        return;
    }
    o[name] = QJsonValue::fromVariant(value);
    const VmSettings s = VmSettings::fromJson(o, settings_);
    const bool changed = !(s == settings_);
    settings_ = s;
    running_.clipboard = s.clipboard;  // the only one that needs no new start
    if (changed) {
        QString error;
        vm_.paths().create();
        if (!saveSettings(vm_.paths().settingsFile(), settings_, &error)) emit message(error, true);
    }
    // Also when nothing changed: the value may have been out of its range, and the control still shows it.
    emit settingsChanged();
    emit restartNeededChanged();
}

void Backend::openDirectory(const QString& directory) {
    QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
}

// Apps and files

void Backend::launch(const QString& package) {
    pendingApp_ = package;
    start();
    if (vm_.state() == VmController::State::Stopped) {
        pendingApp_.clear();
        return;
    }
    emit showAndroid();
    if (vm_.agent().isOnline()) launchPending();
}

void Backend::launchPending() {
    const QString package = std::exchange(pendingApp_, {});
    if (package.isEmpty()) return;
    apps_.used(package);
    vm_.agent().call(QStringLiteral("apps.launch"), {{"package", package}},
                     [this](const QJsonValue&, const QString& e) {
                         if (!e.isEmpty()) emit message(QStringLiteral("应用没有打开：") + e, true);
                     });
}

void Backend::uninstall(const QString& package) {
    vm_.agent().call(
        QStringLiteral("apps.uninstall"), {{"package", package}},
        [this](const QJsonValue&, const QString& e) {
            if (e.isEmpty())
                apps_.refresh();
            else
                emit message(QStringLiteral("没有卸载：") + e, true);
        },
        60000);
}

void Backend::sendFiles(const QList<QUrl>& files) {
    start();
    if (vm_.state() == VmController::State::Stopped) return;
    for (const QUrl& u : files) {
        const QFileInfo f(u.toLocalFile());
        if (!f.isFile()) {
            emit message(QStringLiteral("只能传文件：") + u.fileName(), true);
            continue;
        }
        const bool app = f.suffix().compare(QStringLiteral("apk"), Qt::CaseInsensitive) == 0;
        transfers_.append({f.filePath(), f.fileName(), app});
    }
    emit transferChanged();
    nextTransfer();
}

QString Backend::transferText() const {
    if (transfers_.isEmpty()) return {};
    const Transfer& t = transfers_.first();
    if (!transferring_)
        return QStringLiteral("安卓启动后%1 %2").arg(t.app ? QStringLiteral("安装") : QStringLiteral("发送"), t.name);
    if (transferProgress_ >= 1 && t.app)
        return (installSlow_ ? QStringLiteral("请看安卓里有没有要确认的提示，正在安装 ") : QStringLiteral("正在安装 ")) + t.name;
    return QStringLiteral("正在发送 ") + t.name;
}

void Backend::nextTransfer() {
    if (transferring_ || transfers_.isEmpty() || !vm_.agent().isOnline()) return;
    const Transfer t = transfers_.first();
    transferring_ = true;
    installSlow_ = false;
    transferProgress_ = 0;
    emit transferChanged();
    vm_.agent().sendFile(
        t.file, t.app ? QStringLiteral("apps.install") : QStringLiteral("file.save"), {},
        [this](qint64 sent, qint64 total) {
            transferProgress_ = total > 0 ? double(sent) / double(total) : 1;
            if (transferProgress_ >= 1) installTimer_.start();
            emit transferChanged();
        },
        [this, t](const QJsonValue&, const QString& e) {
            transferring_ = false;
            installTimer_.stop();
            if (!transfers_.isEmpty()) transfers_.removeFirst();
            emit transferChanged();
            if (!e.isEmpty())
                emit message(QStringLiteral("%1：%2").arg(t.name, e), true);
            else if (t.app)
                emit message(QStringLiteral("已安装 ") + t.name, false);
            else
                emit message(t.name + QStringLiteral(" 已放进安卓的“下载”"), false);
            if (t.app && e.isEmpty()) apps_.refresh();
            nextTransfer();
        },
        // The user may have to answer a question in Android.
        t.app ? 60 * 60 * 1000 : 5 * 60 * 1000);
}

// The toolbar

void Backend::key(const QString& name) { vm_.agent().call(QStringLiteral("key"), {{"key", name}}); }
void Backend::rotate() { vm_.agent().call(QStringLiteral("rotate")); }

void Backend::screenshot(VmView* view) {
    if (!view) return;
    view->grabScreen([this](const QImage& image) {
        if (image.isNull()) {
            emit message(QStringLiteral("现在没有画面"), true);
            return;
        }
        const QString directory =
            QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + u'/' + appName();
        QDir().mkpath(directory);
        const QString file = directory + QStringLiteral("/截图_") +
                             QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + QStringLiteral(".png");
        if (image.save(file))
            emit message(QStringLiteral("截图保存在 ") + file, false);
        else
            emit message(QStringLiteral("不能写入 ") + file, true);
    });
}

void Backend::shareClipboard() {
    // The text of other programs only goes over while the user works with this one.
    if (!settings_.clipboard || !vm_.agent().isOnline() ||
        QGuiApplication::applicationState() != Qt::ApplicationActive)
        return;
    const QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty() || text == clipboardText_ || text.size() > kMaxClipboard) return;
    clipboardText_ = text;
    vm_.agent().call(QStringLiteral("clipboard.set"), {{"text", text}});
}

void Backend::handleArguments(const QStringList& arguments) {
    QList<QUrl> files;
    bool launched = false;
    for (qsizetype i = 0; i < arguments.size(); i++) {
        const QString& a = arguments[i];
        if (a == QStringLiteral("--launch") && i + 1 < arguments.size()) {
            const QString package = arguments[++i];
            if (!AppsModel::isPackageName(package)) continue;
            launch(package);
            launched = vm_.state() != VmController::State::Stopped;
        } else if (!a.startsWith(u'-')) {
            files << (a.startsWith(QStringLiteral("file:")) ? QUrl(a) : QUrl::fromLocalFile(a));
        }
    }
    if (!files.isEmpty()) sendFiles(files);
    if (!launched) emit showHome();
}

}  // namespace avm
