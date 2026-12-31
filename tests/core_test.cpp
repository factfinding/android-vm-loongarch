// SPDX-License-Identifier: GPL-3.0-or-later
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "agentframe.h"
#include "appupdater.h"
#include "gamepads.h"
#include "hostcheck.h"
#include "imagestore.h"
#include "paths.h"
#include "qemuargs.h"
#include "vmsettings.h"

using namespace avm;

// Serves files over HTTP, with byte ranges or without, and counts the requests.
class FileServer : public QObject {
public:
    explicit FileServer(bool ranges) : ranges_(ranges) {
        server_.listen(QHostAddress::LocalHost);
        connect(&server_, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* c = server_.nextPendingConnection()) {
                connections++;
                connect(c, &QTcpSocket::disconnected, c, &QObject::deleteLater);
                connect(c, &QTcpSocket::readyRead, this, [this, c] { answer(c); });
            }
        });
    }
    QUrl url(const QString& name) const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(server_.serverPort()).arg(name));
    }
    QHash<QString, QByteArray> files;
    int connections = 0;
    int ranged = 0;

private:
    void answer(QTcpSocket* c) {
        QByteArray& in = input_[c];
        in += c->readAll();
        if (!in.contains("\r\n\r\n")) return;
        const QList<QByteArray> lines = in.left(in.indexOf("\r\n\r\n")).split('\n');
        in.clear();
        const QByteArray body = files.value(QString::fromLatin1(lines[0].split(' ').value(1).mid(1)));
        qint64 from = 0, to = body.size() - 1;
        bool range = false;
        for (const QByteArray& l : lines) {
            if (!ranges_ || !l.toLower().startsWith("range: bytes=")) continue;
            const QList<QByteArray> r = l.trimmed().mid(13).split('-');
            from = r[0].toLongLong();
            if (!r.value(1).isEmpty()) to = r[1].toLongLong();
            range = true;
            ranged++;
        }
        QByteArray out = range ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
        if (range)
            out += "Content-Range: bytes " + QByteArray::number(from) + '-' + QByteArray::number(to) + '/' +
                   QByteArray::number(body.size()) + "\r\n";
        out += "Content-Length: " + QByteArray::number(to - from + 1) + "\r\nConnection: close\r\n\r\n";
        c->write(out + body.mid(from, to - from + 1));
        c->disconnectFromHost();
    }

    QTcpServer server_;
    bool ranges_;
    QHash<QTcpSocket*, QByteArray> input_;
};

class CoreTest : public QObject {
    Q_OBJECT

    static QemuConfig config() {
        QemuConfig c;
        c.kernel = "/i/vmlinux.efi";
        c.ramdisk = "/i/ramdisk.img";
        c.system = "/i/system.img";
        c.vendor = "/i/vendor.img";
        c.metadata = "/d/metadata.qcow2";
        c.data = "/d/data.qcow2";
        c.renderNode = "/dev/dri/renderD128";
        c.gpuDriver = "amdgpu";
        c.qmpSocket = "/r/qmp";
        c.agentSocket = "/r/agent";
        return c;
    }
    // All values of an option
    static QStringList values(const QStringList& a, const QString& option) {
        QStringList v;
        for (qsizetype i = 0; i + 1 < a.size(); i++) {
            if (a[i] == option) v << a[i + 1];
        }
        return v;
    }

private slots:
    void settingsStayInRange() {
        const VmSettings d;
        const VmSettings s = VmSettings::fromJson(
            {{"cpus", 0}, {"memoryMb", 1}, {"width", 1921}, {"dpi", 9999}, {"adbPort", 80}, {"gpu", "x"}}, d);
        QCOMPARE(s.cpus, 1);
        QCOMPARE(s.memoryMb, VmSettings::kMinMemoryMb);
        QCOMPARE(s.width, 1920);
        QCOMPARE(s.height, d.height);
        QCOMPARE(s.dpi, VmSettings::kMaxDpi);
        QCOMPARE(s.adbPort, 5565);
        QCOMPARE(s.gpu, "auto");
    }

    void settingsForAndroid() {
        VmSettings s = VmSettings::fromJson({{"model", " A\nro.secure=0\x01 "}, {"fastNan", false}, {"adb", true}}, {});
        QCOMPARE(s.model, "Aro.secure=0");
        auto p = androidProperties(s);
        // These two come from the computer.
        p.removeIf([](const auto& x) { return x.first == "persist.sys.timezone" || x.first == "ro.product.locale"; });
        const decltype(p) expected{{"ro.product.model", "Aro.secure=0"},     {"persist.avm.gpu_identity", ""},
                                   {"berberis.fz_ignore", "1"},              {"berberis.fast_nan", "0"},
                                   {"berberis.fast_estimate", "1"},          {"ro.avm.adb", "1"}};
        QCOMPARE(p, expected);
        s.brand = QString(50, QChar(0x4e2d));  // 150 bytes
        s.clamp();
        QCOMPARE(s.brand.size(), 30);
        QCOMPARE(VmSettings::fromJson(s.toJson(), {}), s);
    }

    void settingsForHost() {
        QCOMPARE(VmSettings::forHost(16, 32000).cpus, 8);
        QCOMPARE(VmSettings::forHost(16, 32000).memoryMb, 8192);
        QCOMPARE(VmSettings::forHost(8, 16000).memoryMb, 7168);
        QCOMPARE(VmSettings::forHost(4, 4000).memoryMb, 3072);
    }

    void settingsFile() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.json");
        VmSettings s, d;
        s.cpus = 6;
        s.adb = true;
        s.gpu = "venus";
        QVERIFY(saveSettings(file, s));
        QString error;
        QCOMPARE(loadSettings(file, d, &error), s);
        QVERIFY(error.isEmpty());
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ broken");
        f.close();
        QCOMPARE(loadSettings(file, d, &error), d);
        QVERIFY(!error.isEmpty());
        QCOMPARE(loadSettings(dir.filePath("none"), d, &error), d);
        QVERIFY(error.isEmpty());
    }

    void qemuNative() {
        const QStringList a = qemuArguments(config());
        QVERIFY(values(a, "-machine").first().startsWith("virt,highmem-mmio=on,highmem-mmio-size=64G"));
        QVERIFY(values(a, "-device").contains(
            "virtio-gpu-gl-pci,blob=on,drm_native_context=on,hostmem=4G,xres=1920,yres=1080,addr=0x9"));
        QCOMPARE(values(a, "-display"), QStringList("dbus,p2p=yes,gl=on,rendernode=/dev/dri/renderD128"));
        QVERIFY(values(a, "-append").first().contains("androidboot.vulkan=radeon"));
        // Android finds its disks by their order.
        const QStringList drives = values(a, "-drive");
        QCOMPARE(drives.size(), 4);
        QCOMPARE(drives[0], "if=none,id=system,format=raw,readonly=on,file=/i/system.img");
        QCOMPARE(drives[3], "if=none,id=data,format=qcow2,discard=unmap,file=/d/data.qcow2");
        // adb is off.
        QCOMPARE(values(a, "-netdev"), QStringList("user,id=net"));
    }

    void qemuOtherGpus() {
        QemuConfig c = config();
        c.gpuDriver = "xe";
        QCOMPARE(effectiveGpu(c), "venus");
        QVERIFY(values(qemuArguments(c), "-append").first().contains("androidboot.vulkan=virtio"));
        QVERIFY(values(qemuArguments(c), "-device").contains(
            "virtio-gpu-gl-pci,blob=on,venus=on,hostmem=4G,xres=1920,yres=1080,addr=0x9"));
        for (const char* driver : {"xe", "amdgpu"}) {  // an old kernel
            c.gpuDriver = driver;
            c.gpuMemoryInGuest = false;
            QCOMPARE(effectiveGpu(c), "virgl");
        }
        c.renderNode.clear();
        QCOMPARE(effectiveGpu(c), "2d");
        QCOMPARE(values(qemuArguments(c), "-display"), QStringList("dbus,p2p=yes,gl=off"));
        c = config();
        c.settings.gpu = "venus";
        QCOMPARE(effectiveGpu(c), "venus");
    }

    void qemuPathsWithCommas() {
        QemuConfig c = config();
        c.data = "/d,x/data.qcow2";
        QVERIFY(values(qemuArguments(c), "-drive")[3].endsWith("file=/d,,x/data.qcow2"));
    }

    void qemuOptions() {
        QemuConfig c = config();
        c.settings.adb = true;
        c.settings.sound = false;
        const QStringList a = qemuArguments(c);
        QCOMPARE(values(a, "-netdev"), QStringList("user,id=net,hostfwd=tcp:127.0.0.1:5565-:5555"));
        QVERIFY(values(a, "-audiodev").isEmpty());
        // Every PCI device has another address.
        QStringList used;
        for (const QString& d : values(a, "-device")) {
            const qsizetype i = d.indexOf(",addr=");
            if (i < 0) continue;
            QVERIFY2(!used.contains(d.mid(i)), qPrintable(d));
            used << d.mid(i);
        }
    }

    void frames() {
        AgentFrameReader r;
        const QByteArray one = encodeJson({{"id", 1}}), two = encodeData(7, "abc");
        // The rest of an old frame, a mark without sense, then two frames in small pieces
        const QByteArray all = QByteArray("rest\xA5\x5A\x09\x00\xff\xff\xff\xff", 12) + one + two;
        QList<AgentFrame> got;
        for (char c : all) {
            r.feed(QByteArray(1, c));
            while (auto f = r.next()) got << *f;
        }
        QCOMPARE(got.size(), 2);
        QCOMPARE(got[0].kind, quint8(AgentFrame::Json));
        QCOMPARE(QJsonDocument::fromJson(got[0].payload).object()["id"].toInt(), 1);
        QCOMPARE(got[1].payload, QByteArray("\x07\0\0\0abc", 7));
    }

    void cpuInfo() {
        HostFacts f;
        parseCpuInfo("system type\t: generic-loongson-machine\nprocessor\t: 0\nFeatures\t\t: cpucfg lam ual fpu lsx "
                     "lasx crc32 complex crypto lvz lbt_x86 lbt_arm lbt_mips\n", &f);
        QVERIFY(f.lvz && f.lsx && f.lbt);
        HostFacts g;
        parseCpuInfo("Features\t: cpucfg lam ual fpu lsx\n", &g);
        QVERIFY(!g.lvz && g.lsx && !g.lbt);
    }

    void gpuOrder() {
        // The monitor is on the Intel GPU, the AMD GPU only computes.
        QList<GpuInfo> g{{"a", "amdgpu", false}, {"b", "xe", true}};
        sortGpus(&g);
        QCOMPARE(g.first().node, "b");
        g = {{"a", "xe", true}, {"b", "amdgpu", true}};
        sortGpus(&g);
        QCOMPARE(g.first().node, "b");
        g = {{"a", "nouveau", false}, {"b", "amdgpu", false}};  // a monitor on a card without 3D, or none
        sortGpus(&g);
        QCOMPARE(g.first().node, "b");
        QVERIFY(kernelMapsGpuMemory("6.13.0-rc1") && kernelMapsGpuMemory("7.1.13-aosc-main-16k"));
        QVERIFY(!kernelMapsGpuMemory("6.12.97") && !kernelMapsGpuMemory("6.6.0-loong64-desktop"));
    }

    void hostChecks() {
        HostFacts f;
        f.arch = "loongarch64";
        f.lvz = f.lsx = f.lbt = f.kvmExists = f.kvmUsable = f.kvmHasLbt = true;
        f.memoryMb = 32000;
        f.diskFreeMb = 100000;
        f.gpus = {{"/dev/dri/renderD128", "amdgpu"}};
        for (const CheckResult& r : checkHost(f)) QVERIFY2(r.level == CheckResult::Ok, qPrintable(r.id));
        f.kvmUsable = false;
        QVERIFY(!canRun(checkHost(f)));
        bool fixable = false;
        for (const CheckResult& r : checkHost(f)) fixable |= r.fixable;
        QVERIFY(fixable);
        f.kvmUsable = true;
        f.kvmHasLbt = false;
        f.gpus.clear();
        QVERIFY(canRun(checkHost(f)));
    }

    void gamepads() {
        // An Xbox pad: A B X Y ... and sticks; a joystick: trigger and two axes
        QVERIFY(isGamepad({0x130, 0x131, 0x133, 0x134, 0x13b}, {0, 1, 2, 3, 4, 5, 16, 17}));
        QVERIFY(isGamepad({0x120, 0x121}, {0, 1}));
        QVERIFY(!isGamepad({0x120}, {0}));
        // Keyboards, mice and the touch pad of a DualSense
        QVERIFY(!isGamepad({30, 31, 57}, {}));
        QVERIFY(!isGamepad({0x110, 0x111}, {}));
        QVERIFY(!isGamepad({0x110, 0x130, 0x14a, 0x145}, {0, 1, 0x35, 0x36}));
        GamepadInfo i;
        i.name = QStringLiteral("Pad");
        i.vendor = 0x45e;
        i.keys = {0x130};
        i.axes = {{0, 5, -32768, 32767, 16, 128, 0}};
        const QJsonObject o = i.toJson(3);
        QCOMPARE(o["pad"].toInt(), 3);
        QCOMPARE(o["vendor"].toInt(), 0x45e);
        QCOMPARE(o["axes"].toArray()[0].toArray().size(), 7);
        QCOMPARE(o["axes"].toArray()[0].toArray()[2].toInt(), -32768);
    }

    void versions() {
        QVERIFY(compareVersions("0.2.0", "0.1.1") > 0);
        QVERIFY(compareVersions("0.10.0", "0.9.9") > 0);
        QVERIFY(compareVersions("20261230", "20261220.2") > 0);
        QVERIFY(compareVersions("20261220.2", "20261220.10") < 0);
        QCOMPARE(compareVersions("1.2.3", "1.2.3"), 0);
    }

    void manifestProgram() {
        const QByteArray sha(64, 'a');
        QString files;
        for (const char* n : ImageManifest::kFiles)
            files += QStringLiteral(R"({"name":"%1","url":"%1","size":1,"sha256":"%2"},)").arg(n, sha);
        files.chop(1);
        const QString json = QStringLiteral(R"({"format":1,"version":"20261230","files":[%1],
            "program":{"version":"0.2.0","packages":[{"arch":"%2","url":"p.tar.xz","size":5,"sha256":"%3"},
            {"arch":"other","url":"q","size":5,"sha256":"%3"}]}})").arg(files, QSysInfo::currentCpuArchitecture(), sha);
        QString error;
        const auto m = ImageManifest::parse(json.toUtf8(), QUrl("https://example.org/a/manifest.json"), &error);
        QVERIFY2(m, qPrintable(error));
        QCOMPARE(m->program.version, QStringLiteral("0.2.0"));
        QCOMPARE(m->program.url, QUrl("https://example.org/a/p.tar.xz"));
        QCOMPARE(m->program.size, 5);
        // Without it, as from older manifests
        const auto old = ImageManifest::parse(QStringLiteral(R"({"format":1,"version":"1","files":[%1]})").arg(files).toUtf8(), {}, &error);
        QVERIFY(old && old->program.version.isEmpty());
    }

    // P/bin/avm as a shell script: it says it started, or it fails.
    static void program(const QString& dir, const QString& version, bool works, const QString& data) {
        QDir().mkpath(dir + "/bin");
        QFile f(dir + "/bin/avm");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(works ? QStringLiteral("#!/bin/sh\necho %1 > %2/updates/started\n").arg(version, data).toUtf8()
                      : QByteArray("#!/bin/sh\nexit 1\n"));
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QFile v(dir + "/version");
        QVERIFY(v.open(QIODevice::WriteOnly));
        v.write(version.toUtf8());
    }
    static QString version(const QString& dir) {
        QFile v(dir + "/version");
        return v.open(QIODevice::ReadOnly) ? QString::fromUtf8(v.readAll()) : QString();
    }

    void replaceProgram() {
        QTemporaryDir t;
        const Paths p{t.path() + "/android-vm", t.path() + "/data", t.path() + "/run"};
        QVERIFY(p.create());
        program(p.program, "old", true, p.data);
        QString failure;
        QVERIFY(!AppUpdater::applyStaged(p, {}, &failure));  // nothing waits
        program(p.program + ".new", "new", true, p.data);
        QVERIFY(AppUpdater::staged(p).isEmpty());  // not unpacked by the updater
        QFile m(p.program + ".new/.avm-update");
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write("0.9.0");
        m.close();
        QCOMPARE(AppUpdater::staged(p), QStringLiteral("0.9.0"));
        QVERIFY(AppUpdater::applyStaged(p, {}, &failure));
        QCOMPARE(version(p.program), QStringLiteral("new"));
        QCOMPARE(version(p.program + ".old"), QStringLiteral("old"));
        QVERIFY(!QFile::exists(p.program + ".new"));

        // A new version that does not start: the old one comes back, and it is not tried again.
        program(p.program + ".new", "broken", false, p.data);
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write("0.9.1");
        m.close();
        QVERIFY(!AppUpdater::applyStaged(p, {}, &failure));
        QVERIFY(failure.contains("0.9.1"));
        QCOMPARE(version(p.program), QStringLiteral("new"));
        AppUpdater u(p);
        u.offer({"0.9.1", QUrl("https://example.org/x"), 5, QByteArray(64, 'a')});
        QCOMPARE(u.state(), AppUpdater::State::Idle);
        u.offer({"0.0.1", QUrl("https://example.org/x"), 5, QByteArray(64, 'a')});  // older than this one
        QCOMPARE(u.state(), AppUpdater::State::Idle);
    }

private:
    // The four files of a version, of about the given size, on a server
    static ImageManifest serve(FileServer& server, qint64 size) {
        ImageManifest m;
        m.version = "1";
        int seed = 1;
        for (const char* n : ImageManifest::kFiles) {
            QByteArray b(size + seed * 7, Qt::Uninitialized);
            for (qsizetype i = 0; i < b.size(); i++) b[i] = char((i * 31 + seed * 17) ^ (i >> 9));
            seed++;
            server.files[n] = b;
            m.files.append({n, server.url(n), b.size(), QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()});
        }
        return m;
    }

    static bool installAll(ImageStore& store, const ImageManifest& m) {
        QSignalSpy done(&store, &ImageStore::installed), failed(&store, &ImageStore::failed);
        store.install(m);
        if (!QTest::qWaitFor([&] { return done.size() + failed.size() > 0; }, 20000)) return false;
        if (!failed.isEmpty()) qWarning() << failed.first().first().toString();
        return done.size() == 1;
    }

    static void checkFiles(const QString& dir, FileServer& server) {
        for (const char* n : ImageManifest::kFiles) {
            QFile f(dir + "/1/" + n);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), server.files[n]);
        }
        QCOMPARE(QDir(dir + "/1").entryList(QDir::Files).size(), 4);  // no lists of pieces left
    }

private slots:
    void downloadsPiecesAtOnce() {
        QTemporaryDir dir;
        FileServer server(true);
        const ImageManifest m = serve(server, 10000);
        ImageStore store(dir.path());
        store.setPieceSize(1000);
        QVERIFY(installAll(store, m));
        checkFiles(dir.path(), server);
        QCOMPARE(store.currentVersion(), QStringLiteral("1"));
        QVERIFY(server.connections >= 40);  // a connection for every piece
    }

    void takesWholeFilesFromServersWithoutRanges() {
        QTemporaryDir dir;
        FileServer server(false);
        const ImageManifest m = serve(server, 10000);
        ImageStore store(dir.path());
        store.setPieceSize(1000);
        QVERIFY(installAll(store, m));
        checkFiles(dir.path(), server);
    }

    void continuesWhatWasThere() {
        QTemporaryDir dir;
        FileServer server(true);
        const ImageManifest m = serve(server, 10000);
        // An older program got the start of one file; another file is complete with its list of pieces.
        QDir().mkpath(dir.path() + "/.part-1");
        QFile old(dir.path() + "/.part-1/system.img");
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write(server.files["system.img"].left(4321));
        old.close();
        QFile vendor(dir.path() + "/.part-1/vendor.img");
        QVERIFY(vendor.open(QIODevice::WriteOnly));
        vendor.write(server.files["vendor.img"]);
        vendor.close();
        QFile list(dir.path() + "/.part-1/vendor.img.pieces");
        QVERIFY(list.open(QIODevice::WriteOnly));
        list.write("1000\n0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n");
        list.close();
        ImageStore store(dir.path());
        store.setPieceSize(1000);
        QVERIFY(installAll(store, m));
        checkFiles(dir.path(), server);
        // system.img: pieces 0-3 were there; vendor.img: none fetched
        QCOMPARE(server.ranged, 11 + 11 + (11 - 4));
    }
};

QTEST_GUILESS_MAIN(CoreTest)
#include "core_test.moc"
