// SPDX-License-Identifier: GPL-3.0-or-later
// The whole way: QEMU with the test guest, the picture, the input and the service.
#include <signal.h>

#include <QFile>
#include <QJsonArray>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "displayclient.h"
#include "keymap.h"
#include "vmcontroller.h"
#include "vmview.h"

using namespace avm;
using State = VmController::State;

#define BOOT() \
    boot();    \
    if (QTest::currentTestFailed()) return

class VmTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<VmController> vm_;

    QemuConfig config() const {
        QemuConfig c;
        c.arch = QSysInfo::currentCpuArchitecture();
        c.settings.cpus = 2;
        c.settings.memoryMb = 2048;
        c.settings.width = 1280;
        c.settings.height = 720;
        c.settings.sound = false;
        c.kernel = qEnvironmentVariable("AVM_TEST_KERNEL");
        c.ramdisk = qEnvironmentVariable("AVM_TEST_INITRD");
        c.data = vm_->paths().vm() + "/data.qcow2";
        return c;
    }
    Paths paths() const { return {dir_->path(), dir_->path() + "/data", dir_->path() + "/run"}; }
    QString serial() const {
        QFile f(paths().serialLog());
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll().replace("\r", "")) : QString();
    }
    bool waitSerial(const QString& text, int ms = 5000) const {
        const bool ok = QTest::qWaitFor([&] { return serial().contains(text); }, ms);
        if (!ok) qWarning().noquote() << "not found:" << text << "\n" << serial().right(1500);
        return ok;
    }
    void boot() {
        QSignalSpy failed(vm_.get(), &VmController::failed);
        vm_->start(config());
        QVERIFY(QTest::qWaitFor([&] { return vm_->state() == State::Running || failed.count(); }, 10000));
        QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
        QVERIFY(waitSerial("ready\n", 60000));
        QVERIFY(QTest::qWaitFor([&] { return vm_->agent().isOnline(); }, 5000));
    }
    bool openDisplay(DisplayClient& d) {
        QString error = "no answer";
        bool done = false;
        vm_->openDisplay([&](int fd, const QString& e) {
            error = e;
            done = true;
            if (fd >= 0) d.open(fd);
        });
        if (!QTest::qWaitFor([&] { return done; }, 5000) || !error.isEmpty()) {
            qWarning() << error;
            return false;
        }
        return QTest::qWaitFor([&] { return d.frame().size() == QSize(1280, 720); }, 10000);
    }
    static QColor at(const DisplayClient& d, int x, int y) { return d.frame().pixels->image.pixelColor(x, y); }

private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsEmpty("AVM_TEST_KERNEL") || qEnvironmentVariableIsEmpty("AVM_QEMU"))
            QSKIP("no test guest");
    }
    void init() {
        dir_ = std::make_unique<QTemporaryDir>();
        vm_ = std::make_unique<VmController>(paths());
    }
    void cleanup() {
        vm_->kill();
        (void)QTest::qWaitFor([&] { return vm_->state() == State::Stopped; }, 10000);
        vm_.reset();
        dir_.reset();
    }

    void pictureAndInput() {
        BOOT();
        DisplayClient d;
        QVERIFY(openDisplay(d));
        QVERIFY(d.frame().pixels);
        // The marks in the corners. The text cursor of the guest covers the very first pixels.
        QTRY_COMPARE(at(d, 32, 32), QColor(255, 0, 0));
        QCOMPARE(at(d, 1248, 32), QColor(0, 255, 0));
        QCOMPARE(at(d, 32, 688), QColor(0, 0, 255));
        QCOMPARE(at(d, 1248, 688), QColor(255, 255, 255));
        QCOMPARE(at(d, 640, 360), QColor(0x10, 0x20, 0x30));

        d.touch(DisplayClient::Touch::Begin, 0, 300, 200);
        d.touch(DisplayClient::Touch::Begin, 1, 900, 500);
        d.touch(DisplayClient::Touch::Update, 0, 320, 200);
        d.touch(DisplayClient::Touch::End, 0, 320, 200);
        d.touch(DisplayClient::Touch::End, 1, 900, 500);
        QVERIFY(waitSerial("touch 1 up"));
        // One pixel less or more comes from the touch screen's own scale.
        static const QRegularExpression down("touch 0 down (\\d+) (\\d+)");
        const auto m = down.match(serial());
        QVERIFY2(m.hasMatch(), qPrintable(serial().right(500)));
        QVERIFY(qAbs(m.captured(1).toInt() - 300) <= 1 && qAbs(m.captured(2).toInt() - 200) <= 1);
        QVERIFY(serial().contains("touch 0 move") && serial().contains("touch 1 down"));
        QTRY_COMPARE(at(d, 300, 200), QColor(0xff, 0xff, 0));
        QTRY_COMPARE(at(d, 900, 500), QColor(0xff, 0x80, 0));
    }

    void keys() {
        BOOT();
        DisplayClient d;
        QVERIFY(openDisplay(d));
        // Every key of the table arrives as the key that it stands for.
        QStringList wrong;
        for (int k = 1; k < 256; k++) {
            const int q = qnumFromLinux(k);
            if (!q) continue;
            d.key(q, true);
            d.key(q, false);
            if (!QTest::qWaitFor([&] { return serial().contains(QStringLiteral("key %1 0\n").arg(k)); }, 1000))
                wrong << QStringLiteral("%1 (%2)").arg(k).arg(q, 0, 16);
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(", ") + "\n" + serial().right(300)));
    }

    void service() {
        BOOT();
        AgentClient& a = vm_->agent();
        QCOMPARE(a.info()["protocol"].toInt(), 1);
        QJsonValue apps;
        QString error;
        int answers = 0;
        a.call("apps.list", {}, [&](const QJsonValue& r, const QString& e) { apps = r, error = e, answers++; });
        QTRY_COMPARE(answers, 1);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(apps.toArray().size(), 2);
        QCOMPARE(apps[0]["label"].toString(), "示例一");
        a.call("unknown", {}, [&](const QJsonValue&, const QString& e) { error = e, answers++; });
        QTRY_COMPARE(answers, 2);
        QCOMPARE(error, "no such method");

        QSignalSpy events(&a, &AgentClient::event);
        a.call("clipboard.set", {{"text", "从主机来"}});
        QTRY_COMPARE(events.count(), 1);
        QCOMPARE(events[0][1].toJsonObject()["text"].toString(), "from guest");
        QVERIFY(serial().contains("从主机来"));

        QFile f(dir_->filePath("a.apk"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(5 * 1024 * 1024 + 123, 'x'));
        f.close();
        qint64 sent = 0;
        a.sendFile(f.fileName(), "apps.install", {}, [&](qint64 n, qint64) { sent = n; },
                   [&](const QJsonValue&, const QString& e) { error = e, answers++; });
        QTRY_COMPARE_WITH_TIMEOUT(answers, 3, 20000);
        QCOMPARE(error, QString());
        QCOMPARE(sent, 5 * 1024 * 1024 + 123);
        QVERIFY(serial().contains("\"stream\":7"));
    }

    void shutDownAndReboot() {
        BOOT();
        QSignalSpy failed(vm_.get(), &VmController::failed);
        bool wasOffline = false;
        connect(&vm_->agent(), &AgentClient::onlineChanged, this, [&] { wasOffline |= !vm_->agent().isOnline(); });
        vm_->reboot();
        QVERIFY(QTest::qWaitFor([&] { return serial().count("ready\n") == 2; }, 60000));
        QCOMPARE(vm_->state(), State::Running);
        QTRY_VERIFY(wasOffline && vm_->agent().isOnline());
        vm_->agent().disconnect(this);
        vm_->stop();
        QCOMPARE(vm_->state(), State::Stopping);
        QTRY_COMPARE_WITH_TIMEOUT(vm_->state(), State::Stopped, 10000);
        QCOMPARE(failed.count(), 0);
    }

    void survivesTheProgram() {
        BOOT();
        DisplayClient d;
        QVERIFY(openDisplay(d));
        d.close();
        vm_ = std::make_unique<VmController>(paths());  // the program ends and starts again
        QVERIFY(vm_->attach());
        QTRY_COMPARE(vm_->state(), State::Running);
        QTRY_VERIFY(vm_->agent().isOnline());
        DisplayClient again;
        QVERIFY(openDisplay(again));
        QTRY_COMPARE(at(again, 32, 32), QColor(255, 0, 0));
    }

    void crash() {
        BOOT();
        DisplayClient d;
        QVERIFY(openDisplay(d));
        QSignalSpy failed(vm_.get(), &VmController::failed), closed(&d, &DisplayClient::closed);
        QFile pid(paths().pidFile());
        QVERIFY(pid.open(QIODevice::ReadOnly));
        ::kill(pid.readAll().trimmed().toInt(), SIGKILL);
        QTRY_COMPARE(vm_->state(), State::Stopped);
        QCOMPARE(failed.count(), 1);
        QTRY_COMPARE(closed.count(), 1);
        QVERIFY(!vm_->attach());
    }

    void doesNotStart() {
        QSignalSpy failed(vm_.get(), &VmController::failed);
        QemuConfig c = config();
        c.kernel = "/nowhere";
        vm_->start(c);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
        QVERIFY2(failed[0][0].toString().contains("/nowhere"), qPrintable(failed[0][0].toString()));
        QCOMPARE(vm_->state(), State::Stopped);
    }

    void view() {
        BOOT();
        DisplayClient d;
        QVERIFY(openDisplay(d));
        QQuickWindow w;
        w.setColor(Qt::black);
        w.resize(800, 600);  // The picture is 800x450 in it, with 75 lines above and below.
        VmView v(w.contentItem());
        v.setSize({800, 600});
        v.setDisplay(&d);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(v.hasPicture());
        QImage shot;
        const auto color = [&](int x, int y) { return shot.pixelColor(x, y); };
        QTRY_VERIFY((shot = w.grabWindow(), color(20, 95) == QColor(255, 0, 0)));
        QCOMPARE(color(20, 60), QColor(0, 0, 0));
        QCOMPARE(color(780, 95), QColor(0, 255, 0));
        QCOMPARE(color(20, 505), QColor(0, 0, 255));
        QCOMPARE(color(780, 505), QColor(255, 255, 255));

        QTest::mouseClick(&w, Qt::LeftButton, {}, {400, 300});
        QVERIFY(waitSerial("touch 0 up"));
        QVERIFY(serial().contains(QRegularExpression("touch 0 down 6(39|40|41) 3(59|60|61)\n")));
        QTRY_VERIFY((shot = w.grabWindow(), color(400, 300) == QColor(0xff, 0xff, 0)));
        // Outside of the picture
        const qsizetype before = serial().count("down");
        QTest::mouseClick(&w, Qt::LeftButton, {}, {400, 20});
        v.tapKey(keys::kBack);
        QVERIFY(waitSerial("key 158 0"));
        QCOMPARE(serial().count("down"), before);

        // Android draws turned: the picture is upright again, 338 x 600 in the middle, with red at the lower left.
        v.setScreenRotation(1);
        QCOMPARE(v.screenSize(), QSize(720, 1280));
        QTRY_VERIFY((shot = w.grabWindow(), color(245, 580) == QColor(255, 0, 0)));
        QCOMPARE(color(245, 20), QColor(0, 255, 0));
        QCOMPARE(color(555, 580), QColor(0, 0, 255));
        QCOMPARE(color(555, 20), QColor(255, 255, 255));
        QCOMPARE(color(220, 300), QColor(0, 0, 0));
        QTest::mouseClick(&w, Qt::LeftButton, {}, {245, 580});
        QTRY_VERIFY(serial().contains(QRegularExpression("touch 0 down 4[0-9] [23][0-9]\n")));
    }
};

QTEST_MAIN(VmTest)
#include "vm_test.moc"
