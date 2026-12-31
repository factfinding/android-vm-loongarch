// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace avm {

class AgentClient;
class AppsModel;

// The apps of Translation, as rows with one role for each key. A row that stays is changed in place, so that
// what the user has open in it stays open.
class TranslationApps : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    static const QStringList& keys();

    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(rows_.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setRows(const QList<QVariantMap>& rows);
    const QList<QVariantMap>& rows() const { return rows_; }

signals:
    void countChanged();

private:
    QList<QVariantMap> rows_;
};

// The translator of ARM apps in Android: its AOT compilation, the caches of the apps and the
// floating-point settings of each app. The service in Android runs `berberis_aot ctl`.
class Translation : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    // Android answered at least once since it was started.
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY changed)
    // The Android image has no such service.
    Q_PROPERTY(bool unsupported READ isUnsupported NOTIFY changed)
    // Why the AOT service gives no status; empty when it does
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // mode ("all", "selected"), paused, workers, maxWorkers, storeBytes, freeBytes, queued, running
    // ([{text, package}]), system ({on, published, jobs, bytes, queued, failed})
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    // [{packageName, label, iconSource, policy, compile, published, jobs, queued, failed, aotBytes, cacheBytes,
    //   compiling, fz, nan, estimate}], by name; fz, nan and estimate are "" (as the global setting), "1" or "0".
    Q_PROPERTY(avm::TranslationApps* apps READ apps CONSTANT)
    // A change is under way.
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    // The ART compilation of the apps that compileApps() starts: "" (not since Android started), "start",
    // "running" or "done"
    Q_PROPERTY(QString artState READ artState NOTIFY changed)

public:
    Translation(AgentClient* agent, AppsModel* apps, const QString& file, QObject* parent = nullptr);

    bool isLoaded() const { return loaded_; }
    bool isUnsupported() const { return unsupported_; }
    QString error() const { return error_; }
    QVariantMap state() const { return state_; }
    TranslationApps* apps() { return &appList_; }
    bool isBusy() const { return busy_ > 0; }
    QString artState() const { return status_["dexopt"].toString(); }

    // Asks Android again; nothing happens while an answer is awaited.
    Q_INVOKABLE void refresh();
    // A command of `berberis_aot ctl`: mode all|selected, pause, resume, workers N, system on|off,
    // app PACKAGE on|off|default, rebuild PACKAGE|system, clear system, clear PACKAGE aot
    Q_INVOKABLE void command(const QStringList& words);
    // The app's cache with its JIT cache; the app is stopped first.
    Q_INVOKABLE void clearCache(const QString& package);
    // Compiles the Java code of the apps with ART now, which Android does when the device is idle.
    Q_INVOKABLE void compileApps();
    // fz, nan or estimate: "" (as the global setting), "1" or "0"
    Q_INVOKABLE void setOption(const QString& package, const QString& name, const QString& value);

    // The settings of each app, which Android forgets when it ends
    void sendOptions();
    // Android has ended.
    void reset();

    // berberis.<setting>.<package> for each setting, as Android wants them
    static QJsonObject properties(const QJsonObject& options, const QStringList& gone = {});

signals:
    void changed();
    void busyChanged();
    void message(const QString& text, bool error);

private:
    void setStatus(const QJsonObject& status);
    void rebuildList();
    void save();
    void done(bool busy);

    AgentClient* agent_;
    AppsModel* apps_;
    QString file_;
    QJsonObject options_;  // package -> {fz, nan, estimate}
    QJsonObject status_;   // the last answer of Android
    bool loaded_ = false;
    bool unsupported_ = false;
    bool asking_ = false;
    int busy_ = 0;
    QString error_;
    QVariantMap state_;
    TranslationApps appList_;
};

}  // namespace avm
