// SPDX-License-Identifier: GPL-3.0-or-later
// The windows, with QEMU and the test guest behind them. With AVM_SCREENSHOTS=directory it saves what they look like.
#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "appinfo.h"
#include "backend.h"
#include "singleinstance.h"
#include "ui.h"

using namespace avm;

namespace {
QStringList warnings;

void onMessage(QtMsgType type, const QMessageLogContext&, const QString& text) {
    if (type == QtWarningMsg && !text.startsWith("This plugin does not support")) warnings << text;
    fprintf(stderr, "%s\n", qPrintable(text));
}
}  // namespace

class UiTest : public QObject {
    Q_OBJECT

    QTemporaryDir dir_;
    std::unique_ptr<Backend> backend_;
    std::unique_ptr<QQmlApplicationEngine> engine_;
    QQuickWindow *home_ = nullptr, *android_ = nullptr;

    Paths paths() const { return {dir_.path(), dir_.path() + "/data", dir_.path() + "/run"}; }

    void load() {
        backend_ = std::make_unique<Backend>(paths());
        engine_ = std::make_unique<QQmlApplicationEngine>();
        QVERIFY(loadUi(engine_.get()));
        QObject* main = engine_->rootObjects().first();
        home_ = qvariant_cast<QQuickWindow*>(main->property("home"));
        android_ = qvariant_cast<QQuickWindow*>(main->property("android"));
        QVERIFY(home_ && android_);
        QVERIFY(QTest::qWaitForWindowExposed(home_));
    }
    void unload() {
        engine_.reset();
        backend_.reset();
    }
    static QQuickItem* find(QQuickWindow* w, const QString& name) {
        // Popups are beside the content, in the overlay.
        QList<QQuickItem*> todo{w->contentItem()->parentItem() ? w->contentItem()->parentItem() : w->contentItem()};
        todo << w->contentItem()->childItems();
        while (!todo.isEmpty()) {
            QQuickItem* i = todo.takeFirst();
            if (i->objectName() == name && i->isVisible()) return i;
            todo << i->childItems();
        }
        return nullptr;
    }
    static bool click(QQuickWindow* w, const QString& name) {
        QQuickItem* i = find(w, name);
        if (!i) {
            qWarning() << "not there:" << name;
            return false;
        }
        QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
        return true;
    }
    static void shot(QQuickWindow* w, const QString& name) {
        if (!qEnvironmentVariableIsSet("AVM_SCREENSHOTS")) return;
        QTest::qWait(400);  // animations
        w->grabWindow().save(qEnvironmentVariable("AVM_SCREENSHOTS") + '/' + name + ".png");
    }
    void dark(bool on) {
        QObject* theme = engine_->singletonInstance<QObject*>("AndroidVm", "Theme");
        QVERIFY(theme);
        theme->setProperty("dark", on);
    }
    QString serial() const {
        QFile f(paths().serialLog());
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll().replace("\r", "")) : QString();
    }

private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsEmpty("AVM_TEST_KERNEL") || qEnvironmentVariableIsEmpty("AVM_QEMU"))
            QSKIP("no test guest");
        QStandardPaths::setTestModeEnabled(true);
        qputenv("AVM_ANY_ARCH", "1");
        qputenv("HOME", dir_.path().toLocal8Bit());
        qInstallMessageHandler(onMessage);
    }
    void cleanup() {
        const QString text = std::exchange(warnings, {}).join('\n');
        QVERIFY2(text.isEmpty(), qPrintable(text));
    }
    void cleanupTestCase() {
        if (backend_) {
            backend_->kill();
            (void)QTest::qWaitFor([&] { return backend_->phase() == Backend::Off; }, 8000);
        }
        unload();
        qInstallMessageHandler(nullptr);
    }

    void firstStart() {
        load();
        QVERIFY(home_->isVisible());
        QVERIFY(!android_->isVisible());
        QCOMPARE(home_->property("setup").toBool(), true);
        shot(home_, "1-setup");

        // An image from a directory: the test guest in the place of Android
        const QString from = dir_.path() + "/image";
        QVERIFY(QDir().mkpath(from));
        QVERIFY(QFile::copy(qEnvironmentVariable("AVM_TEST_KERNEL"), from + "/vmlinux.efi"));
        QVERIFY(QFile::copy(qEnvironmentVariable("AVM_TEST_INITRD"), from + "/ramdisk.img"));
        for (const char* n : {"/system.img", "/vendor.img"}) {
            QFile f(from + n);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.resize(1 << 20));
        }
        backend_->installDirectory(QUrl::fromLocalFile(from));
        QTRY_COMPARE_WITH_TIMEOUT(home_->property("setup").toBool(), false, 20000);
        QVERIFY(backend_->imageVersion().startsWith("local-"));
        shot(home_, "2-home-off");
    }

    void settings() {
        QVERIFY(click(home_, "nav2"));
        QCOMPARE(home_->property("page").toInt(), 2);
        shot(home_, "3-settings");
        backend_->set("cpus", 2);
        backend_->set("memoryMb", 2048);
        backend_->set("width", 1280);
        backend_->set("height", 720);
        backend_->set("sound", false);
        backend_->set("model", "Test\nro.bad=1");
        QCOMPARE(backend_->settings()["model"].toString(), "Testro.bad=1");
        QCOMPARE(find(home_, "resolution")->property("displayText").toString(), "1280 × 720");
        QVERIFY(!backend_->restartNeeded());
        QVERIFY(click(home_, "nav0"));
    }

    void start() {
        QSignalSpy messages(backend_.get(), &Backend::message);
        QVERIFY(click(home_, "start"));
        QVERIFY(android_->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(android_));
        QVERIFY(!backend_->isScreenReady());
        shot(android_, "4-starting");
        const bool on = QTest::qWaitFor([&] { return backend_->phase() == Backend::On; }, 60000);
        QVERIFY2(on, qPrintable(messages.value(0).value(0).toString() + serial().right(500)));
        QFile p(paths().properties());
        QVERIFY(p.open(QIODevice::ReadOnly));
        QVERIFY(p.readAll().contains("ro.product.model=Testro.bad=1\n"));
        QTRY_COMPARE(backend_->apps()->count(), 2);
        QTRY_VERIFY(!backend_->apps()->index(1).data(AppsModel::IconRole).toString().isEmpty());
        QCOMPARE(find(home_, "status")->property("text").toString(), "安卓正在运行");
        auto* view = android_->findChild<VmView*>("view");
        QTRY_VERIFY(view->hasPicture());
        QVERIFY(backend_->isScreenReady());
        QCOMPARE(view->screenSize(), QSize(1280, 720));
        shot(android_, "5-android");
        shot(home_, "6-home-on");
        QVERIFY(click(home_, "nav1"));
        shot(home_, "7-apps");
        dark(true);
        shot(home_, "8-apps-dark");
        QVERIFY(click(home_, "nav2"));
        backend_->set("cpus", 3);
        QVERIFY(backend_->restartNeeded());
        shot(home_, "9-settings-dark");
        QVERIFY(click(home_, "nav0"));
        shot(home_, "10-home-dark");
        dark(false);
    }

    void screenshot() {
        QSignalSpy messages(backend_.get(), &Backend::message);
        android_->requestActivate();
        QVERIFY(click(android_, "screenshot"));
        QTRY_COMPARE(messages.count(), 1);
        const QString text = messages[0][0].toString();
        QVERIFY2(!messages[0][1].toBool(), qPrintable(text));
        const QImage image(text.mid(text.indexOf('/')));
        QCOMPARE(image.size(), QSize(1280, 720));
        QCOMPARE(image.pixelColor(32, 32), QColor(255, 0, 0));
        QCOMPARE(image.pixelColor(1248, 688), QColor(255, 255, 255));
        shot(android_, "11-message");
    }

    void apps() {
        QSignalSpy messages(backend_.get(), &Backend::message);
        const QModelIndex last = backend_->apps()->index(1);
        const QString package = last.data(AppsModel::PackageRole).toString();
        backend_->launch(package);
        QCOMPARE(backend_->apps()->index(0).data(AppsModel::PackageRole).toString(), package);
        QTRY_VERIFY(serial().contains("apps.launch"));
        QFile f(dir_.filePath("示例.apk"));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(QByteArray(3 << 20, 'x')) > 0);
        f.close();
        backend_->handleArguments({f.fileName()});
        QVERIFY(!backend_->transferText().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(messages.count(), 1, 20000);
        QCOMPARE(messages[0][0].toString(), "已安装 示例.apk");
        QVERIFY(backend_->transferText().isEmpty());
        // The guest answers with a text of its own.
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString());
        QGuiApplication::clipboard()->setText("从主机来");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), "from guest");
    }

    void secondStart() {
        SingleInstance first(paths().runtime + "/app"), second(paths().runtime + "/app");
        QSignalSpy arguments(&first, &SingleInstance::arguments);
        QVERIFY(first.claim({}));
        std::thread other([&] {
            SingleInstance s(paths().runtime + "/app");
            QVERIFY(!s.claim({"--launch", "org.example.one"}));
        });
        QTRY_COMPARE(arguments.count(), 1);
        other.join();
        QCOMPARE(arguments[0][0].toStringList(), QStringList({"--launch", "org.example.one"}));
    }

    void closeWhileRunning() {
        home_->close();
        QVERIFY(!home_->isVisible());
        android_->close();
        QVERIFY(android_->isVisible());  // it asks first
        QTRY_VERIFY(find(android_, "confirmYes"));
        shot(android_, "12-leave");
        // The program goes, the virtual machine stays, and the next start finds it.
        unload();
        load();
        QVERIFY(!home_->property("setup").toBool());
        QTRY_COMPARE(backend_->phase(), Backend::On);
        QCOMPARE(backend_->apps()->count(), 2);
        QTRY_VERIFY(!backend_->display()->frame().isNull());
        QVERIFY(click(home_, "stop"));
        QTRY_COMPARE_WITH_TIMEOUT(backend_->phase(), Backend::Off, 15000);
        QCOMPARE(find(home_, "status")->property("text").toString(), "安卓已关机");
    }
};

int main(int argc, char** argv) {
    prepareUi();
    QGuiApplication app(argc, argv);
    UiTest t;
    return QTest::qExec(&t, argc, argv);
}

#include "ui_test.moc"
