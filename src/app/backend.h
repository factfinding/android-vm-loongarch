// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJSEngine>
#include <QSet>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "appinfo.h"
#include "appsmodel.h"
#include "appupdater.h"
#include "displayclient.h"
#include "gamepads.h"
#include "hostcheck.h"
#include "imagestore.h"
#include "translation.h"
#include "vmcontroller.h"
#include "vmview.h"

namespace avm {

struct VmViewElement {
    Q_GADGET
    QML_FOREIGN(avm::VmView)
    QML_NAMED_ELEMENT(VmView)
};

struct DisplayClientElement {
    Q_GADGET
    QML_FOREIGN(avm::DisplayClient)
    QML_ANONYMOUS
};

// What the user interface shows and does
class Backend : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString appName READ appName CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(Phase phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(bool active READ isActive NOTIFY phaseChanged)
    Q_PROPERTY(bool screenReady READ isScreenReady NOTIFY screenReadyChanged)
    Q_PROPERTY(QString foreground READ foreground NOTIFY foregroundChanged)
    Q_PROPERTY(QString foregroundPackage READ foregroundPackage NOTIFY foregroundChanged)
    // The key mapping of the application in front, see KeyMapping::toJson(); empty on Android's home screen
    Q_PROPERTY(QVariantList keyMapping READ keyMapping NOTIFY keyMappingChanged)
    // The keys of the mapping are shown on Android's screen.
    Q_PROPERTY(bool keyHints READ keyHints WRITE setKeyHints NOTIFY keyMappingChanged)
    Q_PROPERTY(int screenRotation READ screenRotation NOTIFY screenRotationChanged)
    Q_PROPERTY(avm::DisplayClient* display READ display CONSTANT)
    Q_PROPERTY(avm::AppsModel* apps READ apps CONSTANT)
    Q_PROPERTY(avm::Translation* translation READ translation CONSTANT)
    // Android's screen is on; when it is off, a click or a key turns it on.
    Q_PROPERTY(bool screenOn READ isScreenOn NOTIFY screenOnChanged)
    Q_PROPERTY(QVariantList checks READ checks NOTIFY checksChanged)
    Q_PROPERTY(bool canRun READ canRun NOTIFY checksChanged)
    Q_PROPERTY(QString imageVersion READ imageVersion NOTIFY imageChanged)
    Q_PROPERTY(bool canDownload READ canDownload CONSTANT)
    Q_PROPERTY(bool installing READ isInstalling NOTIFY installChanged)
    Q_PROPERTY(double installProgress READ installProgress NOTIFY installChanged)
    Q_PROPERTY(QString installText READ installText NOTIFY installChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY restartNeededChanged)
    Q_PROPERTY(int hostCpus READ hostCpus CONSTANT)
    Q_PROPERTY(int hostMemoryMb READ hostMemoryMb CONSTANT)
    Q_PROPERTY(QString dataDirectory READ dataDirectory CONSTANT)
    Q_PROPERTY(QString transferText READ transferText NOTIFY transferChanged)
    Q_PROPERTY(double transferProgress READ transferProgress NOTIFY transferChanged)
    // A new version of the program, see AppUpdater::State
    Q_PROPERTY(int updateState READ updateState NOTIFY updateChanged)
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY updateChanged)
    Q_PROPERTY(double updateProgress READ updateProgress NOTIFY updateChanged)
    Q_PROPERTY(QString updateError READ updateError NOTIFY updateChanged)
    Q_PROPERTY(QString releasesUrl READ releasesUrl CONSTANT)
    // New versions of the program and of Android are downloaded by themselves.
    Q_PROPERTY(bool autoUpdate READ autoUpdate WRITE setAutoUpdate NOTIFY updateChanged)

public:
    enum UpdateState { UpdateIdle, UpdateDownloading, UpdateReady, UpdateManual, UpdateFailed };
    Q_ENUM(UpdateState)
    enum Phase {
        Off,
        Starting,  // QEMU
        Booting,   // Android
        On,
        Stopping,
    };
    Q_ENUM(Phase)

    explicit Backend(const Paths& paths, QObject* parent = nullptr);
    ~Backend() override;
    // The one that main() has made
    static Backend* create(QQmlEngine*, QJSEngine*);

    QString appName() const;
    QString appVersion() const;
    Phase phase() const;
    bool isActive() const { return phase() != Off; }
    // Android itself has drawn something since it was started.
    bool isScreenReady() const { return screenReady_; }
    QString foreground() const { return foreground_; }
    QString foregroundPackage() const { return foregroundPackage_; }
    QVariantList keyMapping() const;
    bool keyHints() const { return keyHints_; }
    void setKeyHints(bool on);
    int screenRotation() const { return screenRotation_; }
    DisplayClient* display() { return &display_; }
    AppsModel* apps() { return &apps_; }
    Translation* translation() { return &translation_; }
    bool isScreenOn() const { return screenOn_; }
    QVariantList checks() const;
    bool canRun() const { return avm::canRun(checks_); }
    QString imageVersion() const { return images_.currentVersion(); }
    bool canDownload() const;
    bool isInstalling() const { return installing_; }
    double installProgress() const { return installProgress_; }
    QString installText() const { return installText_; }
    QVariantMap settings() const { return settings_.toJson().toVariantMap(); }
    bool restartNeeded() const { return isActive() && !(settings_ == running_); }
    int hostCpus() const { return facts_.cpus; }
    int hostMemoryMb() const { return int(facts_.memoryMb); }
    QString dataDirectory() const { return vm_.paths().data; }
    QString transferText() const;
    double transferProgress() const { return transferProgress_; }
    VmController& vm() { return vm_; }
    int updateState() const { return int(updater_.state()); }
    QString updateVersion() const { return updater_.version(); }
    double updateProgress() const { return updater_.progress(); }
    QString updateError() const { return updater_.error(); }
    QString releasesUrl() const { return QString::fromLatin1(kReleasesUrl); }
    bool autoUpdate() const { return autoUpdate_; }
    void setAutoUpdate(bool on);
    // Shows it once the window is there.
    void tellLater(const QString& text);

    Q_INVOKABLE void recheck();
    Q_INVOKABLE void grantKvm();

    Q_INVOKABLE void download();
    Q_INVOKABLE void installDirectory(const QUrl& directory);
    Q_INVOKABLE void cancelInstall();
    // The new version of the program is ready: the program ends and starts again.
    Q_INVOKABLE void restartForUpdate();

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void reboot();
    Q_INVOKABLE void kill();
    // Off and on again, so that new settings take effect
    Q_INVOKABLE void restart();

    Q_INVOKABLE void set(const QString& name, const QVariant& value);
    Q_INVOKABLE void openDirectory(const QString& directory);

    // Starts Android first when it is off.
    Q_INVOKABLE void launch(const QString& package);
    Q_INVOKABLE void uninstall(const QString& package);
    // APK files are installed, other files go to Android's downloads.
    Q_INVOKABLE void sendFiles(const QList<QUrl>& files);
    // back, home, recents, volume_up, volume_down, power
    Q_INVOKABLE void key(const QString& name);
    Q_INVOKABLE void rotate();
    // Turns Android's screen on.
    Q_INVOKABLE void wake();
    Q_INVOKABLE void screenshot(avm::VmView* view);
    // The window with Android has the keyboard now: take the text of the clipboard along.
    Q_INVOKABLE void shareClipboard();
    // For the application in front
    Q_INVOKABLE void setKeyMapping(const QVariantList& mapping);

    // From the command line or from another start of the program
    void handleArguments(const QStringList& arguments);

signals:
    void phaseChanged();
    void screenReadyChanged();
    void foregroundChanged();
    void keyMappingChanged();
    void screenRotationChanged();
    void screenOnChanged();
    void checksChanged();
    void imageChanged();
    void installChanged();
    void settingsChanged();
    void restartNeededChanged();
    void transferChanged();
    void updateChanged();

    void message(const QString& text, bool error);
    // Android cannot shut down by itself; the user can end it the hard way.
    void stopRefused(const QString& reason);
    void showAndroid();
    void showHome();

private:
    struct Transfer {
        QString file;
        QString name;
        bool app;
    };

    void onState();
    void onOnline();
    void setScreenRotation(int rotation);
    void onEvent(const QString& name, const QJsonObject& params);
    void openDisplay();
    void updateScreenReady();
    void nextTransfer();
    void setInstall(bool installing, double progress, const QString& text);
    void launchPending();
    void saveKeyMappings();
    void addGamepad(int id);
    void setScreenOn(bool on);

    static Backend* instance_;

    VmController vm_;
    AppUpdater updater_{vm_.paths()};
    bool autoUpdate_ = true;
    bool quietCheck_ = false;  // the check at the start: nothing to say when nothing is new
    QString imageBefore_;
    DisplayClient display_;
    ImageStore images_;
    AppsModel apps_;
    Translation translation_;
    bool screenOn_ = true;
    HostFacts facts_;
    QList<CheckResult> checks_;
    VmSettings settings_, running_;
    QTimer displayRetry_;
    int displayAttempts_ = 0;
    quint64 scanoutsBefore_ = 0;  // from before Android's last start
    bool screenReady_ = false;
    QString foreground_, foregroundPackage_;
    QJsonObject keyMappings_;  // package -> mapping
    bool keyHints_ = true;
    Gamepads gamepads_;
    QSet<int> gamepadsInAndroid_;
    bool toldNoGamepads_ = false;  // the image is too old
    int screenRotation_ = 0;
    QString pendingApp_;
    QString clipboardText_;  // what both sides have
    QList<Transfer> transfers_;
    bool transferring_ = false;
    QTimer installTimer_;
    bool installSlow_ = false;
    double transferProgress_ = 0;
    bool installing_ = false;
    double installProgress_ = 0;
    QString installText_;
    bool startAgain_ = false;
};

}  // namespace avm
