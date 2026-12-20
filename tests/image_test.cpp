// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "imagestore.h"

using namespace avm;

// A web server for a few files in memory
class Server : public QTcpServer {
public:
    QHash<QString, QByteArray> files;
    bool ranges = true;
    qint64 cutAfter = -1;  // the connection breaks after so many bytes, once
    QStringList requests;

    Server() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* s = nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { serve(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }
    QUrl url(const QString& f) const { return QUrl(QStringLiteral("http://127.0.0.1:%1/v1/%2").arg(serverPort()).arg(f)); }

private:
    void serve(QTcpSocket* s) {
        const QByteArray r = s->readAll();
        const QString name = QString::fromLatin1(r.split(' ').value(1)).section('/', -1);
        qint64 from = 0;
        if (const qsizetype i = r.toLower().indexOf("range: bytes="); i >= 0) from = r.mid(i + 13).split('-')[0].toLongLong();
        requests << name + ':' + QString::number(from);
        if (!files.contains(name)) {
            s->write("HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\nConnection: close\r\n\r\nnone");
            s->disconnectFromHost();
            return;
        }
        if (!ranges) from = 0;
        QByteArray body = files[name].mid(from);
        s->write(from ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n");
        s->write("Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n");
        if (cutAfter >= 0 && body.size() > cutAfter) {
            body.truncate(cutAfter);
            cutAfter = -1;
        }
        s->write(body);
        s->disconnectFromHost();
    }
};

class ImageTest : public QObject {
    Q_OBJECT

    static QByteArray content(int seed) {
        QByteArray b(300000 + seed * 1000, '\0');
        for (qsizetype i = 0; i < b.size(); i++) b[i] = char((i * 31 + seed * 7 + (i >> 9)) & 0xff);
        return b;
    }
    static void fill(Server& s, const QString& version = "1.0") {
        QJsonArray files;
        int seed = 0;
        for (const char* n : ImageManifest::kFiles) {
            const QByteArray b = content(++seed);
            s.files[n] = b;
            files.append(QJsonObject{{"name", n},
                                     {"size", b.size()},
                                     {"sha256", QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex())}});
        }
        s.files["manifest.json"] = QJsonDocument(QJsonObject{{"format", 1}, {"version", version}, {"files", files}}).toJson();
    }
    static std::optional<ImageManifest> manifest(Server& s, ImageStore& store) {
        std::optional<ImageManifest> m;
        auto c = connect(&store, &ImageStore::manifestReady, [&](const ImageManifest& r) { m = r; });
        QSignalSpy ready(&store, &ImageStore::manifestReady), failed(&store, &ImageStore::failed);
        store.fetchManifest(s.url("manifest.json"));
        (void)QTest::qWaitFor([&] { return ready.count() + failed.count() > 0; });
        disconnect(c);
        return m;
    }

private slots:
    void install() {
        Server s;
        fill(s);
        QTemporaryDir dir;
        ImageStore store(dir.path());
        QVERIFY(store.currentDirectory().isEmpty());
        const auto m = manifest(s, store);
        QVERIFY(m);
        QSignalSpy installed(&store, &ImageStore::installed), failed(&store, &ImageStore::failed);
        store.install(*m);
        QVERIFY(installed.wait());
        QCOMPARE(failed.count(), 0);
        QCOMPARE(store.currentVersion(), "1.0");
        QFile f(store.currentDirectory() + "/vendor.img");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), content(4));
        QVERIFY(!store.remove("1.0"));  // in use
    }

    void resume_data() {
        QTest::addColumn<bool>("ranges");
        QTest::newRow("server sends the rest") << true;
        QTest::newRow("server sends everything again") << false;
    }
    void resume() {
        QFETCH(bool, ranges);
        Server s;
        s.ranges = ranges;
        fill(s);
        s.cutAfter = 100000;
        QTemporaryDir dir;
        ImageStore store(dir.path());
        const auto m = manifest(s, store);
        QVERIFY(m);
        s.cutAfter = 100000;
        QSignalSpy installed(&store, &ImageStore::installed);
        store.install(*m);
        QVERIFY(installed.wait(8000));
        QCOMPARE(s.requests.filter("vmlinux.efi"), QStringList({"vmlinux.efi:0", "vmlinux.efi:100000"}));
    }

    void wrongContent() {
        Server s;
        fill(s);
        s.files["system.img"][1000] = 'x';
        QTemporaryDir dir;
        ImageStore store(dir.path());
        const auto m = manifest(s, store);
        QVERIFY(m);
        QSignalSpy installed(&store, &ImageStore::installed), failed(&store, &ImageStore::failed);
        store.install(*m);
        QVERIFY(failed.wait());
        QCOMPARE(installed.count(), 0);
        QVERIFY(store.currentVersion().isEmpty());
        // The good files are kept, and the next attempt works.
        fill(s);
        s.requests.clear();
        store.install(*m);
        QVERIFY(installed.wait());
        QCOMPARE(s.requests, QStringList({"system.img:0", "vendor.img:0"}));
    }

    void manifestAgain() {
        Server s;
        fill(s);
        s.cutAfter = 20;
        QTemporaryDir dir;
        ImageStore store(dir.path());
        QVERIFY(manifest(s, store));
        QCOMPARE(s.requests, QStringList({"manifest.json:0", "manifest.json:0"}));
        // No third request after a cancel
        s.cutAfter = 20;
        QSignalSpy ready(&store, &ImageStore::manifestReady);
        store.fetchManifest(s.url("manifest.json"));
        QVERIFY(QTest::qWaitFor([&] { return s.requests.size() == 3; }));
        QTest::qWait(300);
        store.cancel();
        QTest::qWait(1200);
        QCOMPARE(s.requests.size(), 3);
        QCOMPARE(ready.count(), 0);
    }

    void badManifests() {
        QString e;
        QVERIFY(!ImageManifest::parse("{", QUrl(), &e));
        QVERIFY(!ImageManifest::parse(R"({"format":2,"version":"1","files":[]})", QUrl(), &e));
        QVERIFY(!ImageManifest::parse(R"({"format":1,"version":"../x","files":[]})", QUrl(), &e));
        QVERIFY(!ImageManifest::parse(R"({"format":1,"version":"1","files":[]})", QUrl(), &e));
        Server s;
        QTemporaryDir dir;
        ImageStore store(dir.path());
        QVERIFY(!manifest(s, store));  // 404
        QCOMPARE(s.requests.size(), 1);
        QVERIFY(!store.isBusy());
    }

    void local() {
        QTemporaryDir from, dir;
        int seed = 0;
        for (const char* n : ImageManifest::kFiles) {
            QFile f(from.filePath(n));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(content(++seed));
        }
        ImageStore store(dir.path());
        QSignalSpy installed(&store, &ImageStore::installed), failed(&store, &ImageStore::failed);
        store.installLocal(from.path(), "local-1");
        QVERIFY(installed.wait());
        QCOMPARE(store.currentVersion(), "local-1");
        store.installLocal(dir.path(), "x");  // no images there
        QCOMPARE(failed.count(), 1);
    }
};

QTEST_GUILESS_MAIN(ImageTest)
#include "image_test.moc"
