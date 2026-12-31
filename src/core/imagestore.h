// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <memory>
#include <optional>

class QNetworkReply;

namespace avm {

// One version of Android: the kernel, the ramdisk and the two system images always belong together.
struct ImageManifest {
    struct File {
        QString name;
        QUrl url;
        qint64 size = 0;
        QByteArray sha256;  // hexadecimal
    };
    QString version;
    QString notes;
    QList<File> files;
    // The newest program for this computer's processor; no version when the manifest has none
    struct Program {
        QString version;
        QUrl url;
        qint64 size = 0;
        QByteArray sha256;
    } program;

    static constexpr const char* kFiles[] = {"vmlinux.efi", "ramdisk.img", "system.img", "vendor.img"};

    qint64 totalSize() const;
    // base: where the manifest came from; addresses in it may be relative.
    static std::optional<ImageManifest> parse(const QByteArray& json, const QUrl& base, QString* error);
};

// Below 0, 0 or above 0. Numbers between the dots count as numbers: 0.10 is newer than 0.9, 20261230 than
// 20261220.2.
int compareVersions(const QString& a, const QString& b);

// Android images in <data>/images/<version>. The file "current" there names the one in use.
//
// A file is fetched in pieces of 32 MiB, several at once, each over a connection of its own: a single long
// transfer can become very slow on its way (seen through a proxy at 0.3 MB/s, while a new connection got
// 10 MB/s). <file>.pieces in the download directory lists the pieces that are complete.
class ImageStore : public QObject {
    Q_OBJECT
public:
    explicit ImageStore(const QString& directory, QObject* parent = nullptr);
    ~ImageStore() override;

    QString currentVersion() const;
    // Empty when there is none.
    QString currentDirectory() const;
    bool setCurrent(const QString& version, QString* error = nullptr);
    QStringList versions() const;
    // Only versions that are not in use
    bool remove(const QString& version);

    bool isBusy() const { return busy_; }
    void fetchManifest(const QUrl& url);
    // Continues an interrupted download. The version is used when every file is there and has the right hash.
    void install(const ImageManifest& manifest);
    // Takes the four files of a directory on this computer, without a manifest.
    void installLocal(const QString& directory, const QString& version);
    void cancel();
    // For tests
    void setPieceSize(qint64 bytes) { pieceSize_ = bytes; }

signals:
    void manifestReady(const avm::ImageManifest& manifest);
    void progress(qint64 done, qint64 total);
    void installed(const QString& version);
    void failed(const QString& error);

private:
    void requestManifest();
    struct Piece {
        qint64 start = 0;
        qint64 size = 0;
        qint64 got = 0;
        QPointer<QNetworkReply> reply;
        int attempts = 0;
        bool waiting = false;  // to try again
        bool done = false;
    };
    void nextFile();
    void schedule();
    void startPiece(qsizetype i);
    bool readPiece(qsizetype i, QNetworkReply* r);
    void pieceFinished(qsizetype i, QNetworkReply* r);
    void withoutRanges();
    bool wholeFile(const Piece& p) const;
    void abortPieces();
    void savePieces();
    QString piecesFile() const;
    qint64 fileProgress() const;
    void hashFile();
    void finishFile();
    void fail(const QString& error);
    void finishInstall();
    QString partDirectory() const;

    QString directory_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    QUrl manifestUrl_;
    QTimer manifestRetry_;
    ImageManifest manifest_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    std::unique_ptr<QFile> file_;
    QList<Piece> pieces_;
    qint64 pieceSize_ = 32 * 1024 * 1024;
    bool ranges_ = true;
    int run_ = 0;  // changes when the pieces start over  // false when the server sends only whole files
    qsizetype index_ = 0;
    qint64 before_ = 0;  // bytes of the files that are complete
    int attempts_ = 0;
    bool busy_ = false;
};

}  // namespace avm
