// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <memory>

#include "imagestore.h"
#include "paths.h"

class QNetworkReply;
class QProcess;

namespace avm {

// Keeps the program itself up to date. The program is a directory P anywhere; a new version is downloaded into the
// data directory, checked and unpacked as P.new beside it. When the program starts the next time and Android is off,
// P becomes P.old and P.new becomes P. If the new version does not start, the old one comes back.
class AppUpdater : public QObject {
    Q_OBJECT
public:
    enum class State {
        Idle,
        Downloading,
        Ready,   // waits beside the program for its next start
        Manual,  // the program cannot replace itself: the user downloads it
        Failed,
    };

    explicit AppUpdater(const Paths& paths, QObject* parent = nullptr);
    ~AppUpdater() override;

    State state() const { return state_; }
    QString version() const { return version_; }
    double progress() const { return progress_; }
    QString error() const { return error_; }

    // The newest program from the manifest. Older or equal versions, and one that did not start before, change nothing.
    void offer(const ImageManifest::Program& program);

    // The version in P.new, empty when there is none
    static QString staged(const Paths& paths);
    // At the start, while no other start of the program runs: puts the staged version in place and starts it with
    // the arguments. True: it runs, and this one ends. False: nothing changed, or the new one failed and the old one is
    // back, then failure says why.
    static bool applyStaged(const Paths& paths, const QStringList& arguments, QString* failure);
    // The program has started: the one that started it stops waiting.
    static void confirmStarted(const Paths& paths);
    // Android runs (also from an earlier start of the program)
    static bool vmRunning(const Paths& paths);

signals:
    void changed();

private:
    void setState(State s, const QString& error = {});
    void download();
    void unpack();
    QString downloadFile() const;

    Paths paths_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    std::unique_ptr<QFile> file_;
    std::unique_ptr<QCryptographicHash> hash_;
    QPointer<QProcess> tar_;
    ImageManifest::Program program_;
    State state_ = State::Idle;
    QString version_, error_;
    double progress_ = 0;
};

}  // namespace avm
