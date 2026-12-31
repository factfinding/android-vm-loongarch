// SPDX-License-Identifier: GPL-3.0-or-later
#include "imagestore.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QThreadPool>
#include <algorithm>

namespace avm {

namespace {

constexpr int kMaxAttempts = 5;
constexpr int kManifestAttempts = 3;
constexpr qsizetype kConnections = 4;

// The version names a directory.
bool isVersion(const QString& v) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    return re.match(v).hasMatch();
}

}  // namespace

qint64 ImageManifest::totalSize() const {
    qint64 n = 0;
    for (const File& f : files) n += f.size;
    return n;
}

std::optional<ImageManifest> ImageManifest::parse(const QByteArray& json, const QUrl& base, QString* error) {
    const auto bad = [error](const QString& e) {
        if (error) *error = QStringLiteral("镜像清单不对：") + e;
        return std::nullopt;
    };
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) return bad(pe.errorString());
    const QJsonObject o = doc.object();
    if (o["format"].toInt() != 1) return bad(QStringLiteral("格式版本不认识，请更新程序"));
    ImageManifest m;
    m.version = o["version"].toString();
    m.notes = o["notes"].toString();
    if (!isVersion(m.version)) return bad(QStringLiteral("版本号"));
    const QJsonArray files = o["files"].toArray();
    for (const char* name : kFiles) {
        File f;
        for (const QJsonValue& v : files) {
            if (v["name"].toString() != QLatin1String(name)) continue;
            f.name = QString::fromLatin1(name);
            f.url = base.resolved(QUrl(v["url"].toString(f.name)));
            f.size = v["size"].toInteger();
            f.sha256 = v["sha256"].toString().toLatin1().toLower();
        }
        if (f.name.isEmpty() || f.size <= 0 || f.sha256.size() != 64)
            return bad(QString::fromLatin1(name));
        m.files.append(f);
    }
    // Older programs do not know it, and the format stays.
    const QJsonObject program = o["program"].toObject();
    for (const QJsonValue& v : program["packages"].toArray()) {
        if (v["arch"].toString() != QSysInfo::currentCpuArchitecture()) continue;
        Program p;
        p.version = program["version"].toString();
        p.url = base.resolved(QUrl(v["url"].toString()));
        p.size = v["size"].toInteger();
        p.sha256 = v["sha256"].toString().toLatin1().toLower();
        if (isVersion(p.version) && p.url.isValid() && p.size > 0 && p.sha256.size() == 64) m.program = p;
    }
    return m;
}

int compareVersions(const QString& a, const QString& b) {
    const QStringList x = a.split(u'.'), y = b.split(u'.');
    for (qsizetype i = 0; i < qMax(x.size(), y.size()); i++) {
        const QString p = x.value(i), q = y.value(i);
        bool pn, qn;
        const qlonglong pv = p.toLongLong(&pn), qv = q.toLongLong(&qn);
        if (pn && qn) {
            if (pv != qv) return pv < qv ? -1 : 1;
        } else if (const int c = p.compare(q); c != 0) {
            return c < 0 ? -1 : 1;
        }
    }
    return 0;
}

ImageStore::ImageStore(const QString& directory, QObject* parent) : QObject(parent), directory_(directory) {
    network_.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    network_.setTransferTimeout(30000);
    manifestRetry_.setSingleShot(true);
    connect(&manifestRetry_, &QTimer::timeout, this, &ImageStore::requestManifest);
}

ImageStore::~ImageStore() {
    cancel();
    QThreadPool::globalInstance()->waitForDone();  // installLocal() uses this object
}

QString ImageStore::currentVersion() const {
    QFile f(directory_ + QStringLiteral("/current"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString v = QString::fromUtf8(f.readAll()).trimmed();
    return versions().contains(v) ? v : QString();
}

QString ImageStore::currentDirectory() const {
    const QString v = currentVersion();
    return v.isEmpty() ? v : directory_ + u'/' + v;
}

bool ImageStore::setCurrent(const QString& version, QString* error) {
    QSaveFile f(directory_ + QStringLiteral("/current"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(version.toUtf8() + '\n');
        if (f.commit()) return true;
    }
    if (error) *error = f.errorString();
    return false;
}

QStringList ImageStore::versions() const {
    QStringList found;
    for (const QString& d : QDir(directory_).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
        if (!isVersion(d)) continue;
        if (std::all_of(std::begin(ImageManifest::kFiles), std::end(ImageManifest::kFiles), [&](const char* n) {
                return QFileInfo::exists(directory_ + u'/' + d + u'/' + QLatin1String(n));
            }))
            found.append(d);
    }
    return found;
}

bool ImageStore::remove(const QString& version) {
    if (!isVersion(version) || version == currentVersion()) return false;
    return QDir(directory_ + u'/' + version).removeRecursively();
}

// Starts with a dot, which no version does.
QString ImageStore::partDirectory() const { return directory_ + QStringLiteral("/.part-") + manifest_.version; }

void ImageStore::fetchManifest(const QUrl& url) {
    if (busy_) return;
    busy_ = true;
    attempts_ = 0;
    manifestUrl_ = url;
    requestManifest();
}

void ImageStore::requestManifest() {
    auto* r = network_.get(QNetworkRequest(manifestUrl_));
    reply_ = r;
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        if (!busy_ || reply_ != r) return;
        // Also a connection that was kept from an earlier request and that the server has closed meanwhile
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool refused = status >= 400 && status < 500;
        if (r->error() != QNetworkReply::NoError && !refused && ++attempts_ < kManifestAttempts) {
            manifestRetry_.start(1000 * attempts_);
            return;
        }
        busy_ = false;
        if (r->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("下载镜像清单失败：") + r->errorString());
            return;
        }
        QString error;
        if (const auto m = ImageManifest::parse(r->readAll(), r->url(), &error))
            emit manifestReady(*m);
        else
            emit failed(error);
    });
}

void ImageStore::install(const ImageManifest& manifest) {
    if (busy_) return;
    manifest_ = manifest;
    if (!QDir().mkpath(partDirectory())) {
        emit failed(QStringLiteral("不能创建目录 ") + partDirectory());
        return;
    }
    busy_ = true;
    index_ = -1;
    before_ = 0;
    nextFile();
}

void ImageStore::nextFile() {
    if (++index_ == manifest_.files.size()) {
        finishInstall();
        return;
    }
    const ImageManifest::File& f = manifest_.files[index_];
    file_ = std::make_unique<QFile>(partDirectory() + u'/' + f.name);
    if (!file_->open(QIODevice::ReadWrite)) {
        fail(file_->errorString());
        return;
    }
    run_++;
    ranges_ = true;
    pieces_.clear();
    for (qint64 at = 0; at < f.size; at += pieceSize_) {
        Piece p;
        p.start = at;
        p.size = qMin(pieceSize_, f.size - at);
        pieces_.append(p);
    }
    // The list of complete pieces, or else what an older program got from the start of the file
    QFile list(piecesFile());
    if (list.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> lines = list.readAll().split('\n');
        if (lines.value(0).toLongLong() == pieceSize_ && file_->size() == f.size) {
            for (const QByteArray& l : lines.mid(1)) {
                bool ok;
                const qsizetype n = l.toLongLong(&ok);
                if (ok && n >= 0 && n < pieces_.size()) pieces_[n].done = true;
            }
        }
    } else {
        const qint64 have = file_->size() <= f.size ? file_->size() : 0;
        for (Piece& p : pieces_) p.done = p.start + p.size <= have;
    }
    if (std::all_of(pieces_.begin(), pieces_.end(), [](const Piece& p) { return p.done; })) {
        hashFile();
        return;
    }
    if (file_->size() != f.size && !file_->resize(f.size)) {
        fail(file_->errorString());
        return;
    }
    savePieces();
    emit progress(before_ + fileProgress(), manifest_.totalSize());
    schedule();
}

QString ImageStore::piecesFile() const {
    return partDirectory() + u'/' + manifest_.files[index_].name + QStringLiteral(".pieces");
}

void ImageStore::savePieces() {
    QByteArray b = QByteArray::number(pieceSize_) + '\n';
    for (qsizetype i = 0; i < pieces_.size(); i++)
        if (pieces_[i].done) b += QByteArray::number(i) + '\n';
    QSaveFile list(piecesFile());
    if (list.open(QIODevice::WriteOnly)) {
        list.write(b);
        list.commit();
    }
}

qint64 ImageStore::fileProgress() const {
    qint64 n = 0;
    for (const Piece& p : pieces_) n += p.done ? p.size : p.got;
    return n;
}

void ImageStore::schedule() {
    if (!busy_) return;
    qsizetype active = 0;
    bool all = true;
    for (const Piece& p : pieces_) {
        active += p.reply || p.waiting;
        all = all && p.done;
    }
    if (all) {
        hashFile();
        return;
    }
    const qsizetype connections = ranges_ ? kConnections : 1;
    for (qsizetype i = 0; i < pieces_.size() && active < connections; i++) {
        const Piece& p = pieces_[i];
        if (p.done || p.reply || p.waiting) continue;
        startPiece(i);
        active++;
    }
}

void ImageStore::startPiece(qsizetype i) {
    Piece& p = pieces_[i];
    const ImageManifest::File& f = manifest_.files[index_];
    if (!ranges_) p.got = 0;
    QNetworkRequest request(f.url);
    // Otherwise Qt would unpack what the server packs, and the range would not fit.
    request.setRawHeader("Accept-Encoding", "identity");
    // Every piece over a new connection, so that a slow one does not last.
    request.setRawHeader("Connection", "close");
    if (ranges_)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(p.start + p.got) + '-' +
                                          QByteArray::number(p.start + p.size - 1));
    auto* r = network_.get(request);
    p.reply = r;
    r->setReadBufferSize(4 * 1024 * 1024);
    connect(r, &QNetworkReply::metaDataChanged, this, [this, i, r] {
        if (!busy_ || pieces_.value(i).reply != r) return;
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const Piece& p = pieces_[i];
        if (status == 200 && ranges_ && !wholeFile(p)) {
            QTimer::singleShot(0, this, [this, run = run_] {
                if (busy_ && run == run_) withoutRanges();
            });
        } else if (status == 206 && !r->rawHeader("Content-Range")
                                         .startsWith("bytes " + QByteArray::number(p.start + p.got) + '-')) {
            r->abort();  // tried again
        }
    });
    connect(r, &QNetworkReply::readyRead, this, [this, i, r] {
        if (busy_ && pieces_.value(i).reply == r) readPiece(i, r);
    });
    connect(r, &QNetworkReply::finished, this, [this, i, r] { pieceFinished(i, r); });
}

bool ImageStore::readPiece(qsizetype i, QNetworkReply* r) {
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 && status != 206) return true;  // an error page
    Piece& p = pieces_[i];
    if (status == 200 && ranges_ && !wholeFile(p)) return true;  // the whole file instead of the piece
    const QByteArray b = r->readAll();
    if (b.isEmpty()) return true;
    if (p.got + b.size() > p.size) {
        fail(QStringLiteral("服务器上的文件和清单不一致"));
        return false;
    }
    if (!file_->seek(p.start + p.got) || file_->write(b) != b.size()) {
        fail(file_->errorString());
        return false;
    }
    p.got += b.size();
    p.attempts = 0;
    emit progress(before_ + fileProgress(), manifest_.totalSize());
    return true;
}

void ImageStore::pieceFinished(qsizetype i, QNetworkReply* r) {
    r->deleteLater();
    if (!busy_ || pieces_.value(i).reply != r) return;
    if (!readPiece(i, r)) return;
    Piece& p = pieces_[i];
    p.reply = nullptr;
    if (p.got == p.size) {
        p.done = true;
        if (!file_->flush()) {
            fail(file_->errorString());
            return;
        }
        savePieces();
    } else if (++p.attempts < kMaxAttempts) {
        p.waiting = true;
        QTimer::singleShot(1000 * p.attempts, this, [this, i, run = run_] {
            if (!busy_ || run != run_) return;
            pieces_[i].waiting = false;
            schedule();
        });
        return;
    } else {
        fail(QStringLiteral("下载失败：") + (r->error() != QNetworkReply::NoError ? r->errorString()
                                                                                : QStringLiteral("文件不完整")));
        return;
    }
    schedule();
}

// The server ignores ranges: one connection that takes the whole file.
void ImageStore::withoutRanges() {
    if (!ranges_) return;
    run_++;
    abortPieces();
    ranges_ = false;
    const qint64 size = manifest_.files[index_].size;
    pieces_ = {Piece{0, size}};
    QFile::remove(piecesFile());
    QTimer::singleShot(0, this, &ImageStore::schedule);
}

bool ImageStore::wholeFile(const Piece& p) const {
    return p.start + p.got == 0 && p.size == manifest_.files[index_].size;
}

void ImageStore::abortPieces() {
    for (Piece& p : pieces_) {
        if (!p.reply) continue;
        QNetworkReply* r = p.reply;
        p.reply = nullptr;
        r->abort();
    }
}

// Files are up to 1.5 GB, so let the window live.
void ImageStore::hashFile() {
    abortPieces();
    hash_.reset();
    file_->seek(0);
    const auto hashSome = [this](auto&& self) -> void {
        if (!busy_ || !file_) return;
        const QByteArray b = file_->read(8 * 1024 * 1024);
        if (b.isEmpty()) {
            finishFile();
            return;
        }
        hash_.addData(b);
        QTimer::singleShot(0, this, [self] { self(self); });
    };
    hashSome(hashSome);
}

void ImageStore::finishFile() {
    const ImageManifest::File& f = manifest_.files[index_];
    if (file_->error() != QFile::NoError) {
        fail(file_->errorString());
        return;
    }
    if (hash_.result().toHex() != f.sha256) {
        // Broken data must not stay for the next attempt.
        file_->resize(0);
        QFile::remove(piecesFile());
        fail(QStringLiteral("%1 校验失败，请重新下载").arg(f.name));
        return;
    }
    file_.reset();
    QFile::remove(piecesFile());
    before_ += f.size;
    pieces_.clear();
    emit progress(before_, manifest_.totalSize());
    nextFile();
}

void ImageStore::finishInstall() {
    busy_ = false;
    const QString target = directory_ + u'/' + manifest_.version;
    QDir old(target);
    if (old.exists() && !old.removeRecursively()) {
        emit failed(QStringLiteral("不能替换 ") + target);
        return;
    }
    QString error;
    if (!QDir().rename(partDirectory(), target) || !setCurrent(manifest_.version, &error)) {
        emit failed(QStringLiteral("不能启用新镜像 ") + error);
        return;
    }
    emit installed(manifest_.version);
}

void ImageStore::installLocal(const QString& source, const QString& version) {
    if (busy_) return;
    if (!isVersion(version)) {
        emit failed(QStringLiteral("版本号只能用字母、数字、点和横线"));
        return;
    }
    qint64 total = 0;
    for (const char* n : ImageManifest::kFiles) {
        const QFileInfo f(source + u'/' + QLatin1String(n));
        if (!f.isFile()) {
            emit failed(QStringLiteral("这个目录里没有 ") + QLatin1String(n));
            return;
        }
        total += f.size();
    }
    busy_ = true;
    manifest_ = {};
    manifest_.version = version;
    const QString part = partDirectory();
    QDir(part).removeRecursively();
    QDir().mkpath(part);
    // Copying takes a while; QFile::copy clones on file systems that can.
    QThreadPool::globalInstance()->start([this, source, part, total] {
        qint64 done = 0;
        QString error;
        for (const char* n : ImageManifest::kFiles) {
            const QString name = QLatin1String(n);
            QFile f(source + u'/' + name);
            if (!f.copy(part + u'/' + name)) {
                error = name + QStringLiteral(": ") + f.errorString();
                break;
            }
            done += f.size();
            QMetaObject::invokeMethod(this, [this, done, total] { emit progress(done, total); });
        }
        QMetaObject::invokeMethod(this, [this, error] {
            if (!busy_) return;
            if (error.isEmpty())
                finishInstall();
            else
                fail(error);
        });
    });
}

void ImageStore::fail(const QString& error) {
    busy_ = false;
    abortPieces();
    file_.reset();
    if (reply_) {
        QNetworkReply* r = reply_;
        reply_ = nullptr;
        r->abort();
    }
    emit failed(error);
}

void ImageStore::cancel() {
    if (!busy_) return;
    busy_ = false;
    run_++;
    manifestRetry_.stop();
    abortPieces();
    file_.reset();  // what is there stays for the next attempt
    if (reply_) {
        QNetworkReply* r = reply_;
        reply_ = nullptr;
        r->abort();
        r->deleteLater();
    }
}

}  // namespace avm
