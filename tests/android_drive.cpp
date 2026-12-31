// SPDX-License-Identifier: GPL-3.0-or-later
// The whole program with a real Android image, driven by lines on the standard input. Not a test by itself: Android
// needs the right computer, and somebody has to look at the pictures.
//
//   android_drive DIRECTORY      settings, disks and images are in there
//
// Every command answers with one line. Positions are pixels of Android's screen as it is turned.
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTest>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

#include "backend.h"
#include "ui.h"
#include "vmview.h"

using namespace avm;

namespace {

class Driver : public QObject {
    Q_OBJECT
public:
    explicit Driver(const QString& dir)
        : backend_(Paths{QCoreApplication::applicationDirPath() + "/..", dir + "/data", dir + "/run"}) {
        connect(&backend_, &Backend::message, this,
                [](const QString& text, bool bad) { print((bad ? "! " : "# ") + text); });
        connect(backend_.display(), &DisplayClient::frameChanged, this, [this] { frames_++; });
        if (!loadUi(&engine_)) qFatal("no windows");
        QObject* main = engine_.rootObjects().first();
        home_ = qvariant_cast<QQuickWindow*>(main->property("home"));
        android_ = qvariant_cast<QQuickWindow*>(main->property("android"));
        view_ = android_->findChild<VmView*>("view");
    }

    static void print(const QString& s) { std::cout << s.toStdString() << std::endl; }

    void run(const QString& line) {
        const QStringList a = line.split(u' ', Qt::SkipEmptyParts);
        if (a.isEmpty() || a[0].startsWith(u'#')) return;
        const QString rest = line.section(u' ', 1);
        QElapsedTimer t;
        t.start();
        QString r = "ok";
        const auto phase = [&](Backend::Phase p, int ms) {
            // Off is the end of every attempt.
            const bool done = QTest::qWaitFor([&] { return backend_.phase() == p || backend_.phase() == Backend::Off; }, ms);
            if (!done || backend_.phase() != p) r = done ? "IT ENDED" : "TIMEOUT";
        };
        const auto number = [&](int i) { return a.value(i).toDouble(); };
        if (a[0] == "image") {
            backend_.installDirectory(QUrl::fromLocalFile(rest));
            if (!QTest::qWaitFor([&] { return !backend_.isInstalling(); }, 120000)) r = "TIMEOUT";
            r += " " + backend_.imageVersion();
        } else if (a[0] == "download") {
            backend_.download();
            if (!QTest::qWaitFor([&] { return !backend_.isInstalling(); }, 3600000)) r = "TIMEOUT";
            r += " " + backend_.imageVersion();
        } else if (a[0] == "set") {
            const QString v = line.section(u' ', 2);
            bool isNumber = false;
            const int n = v.toInt(&isNumber);
            backend_.set(a.value(1), v == "true" || v == "false" ? QVariant(v == "true")
                                     : isNumber                  ? QVariant(n)
                                                                 : QVariant(v));
        } else if (a[0] == "start") {
            backend_.start();
            android_->show();
            phase(Backend::On, 120000);
        } else if (a[0] == "stop") {
            backend_.stop();
            phase(Backend::Off, 70000);
        } else if (a[0] == "kill") {
            backend_.kill();
            phase(Backend::Off, 10000);
        } else if (a[0] == "reboot") {
            backend_.reboot();
            if (!QTest::qWaitFor([&] { return backend_.phase() != Backend::On; }, 60000)) r = "TIMEOUT";
            phase(Backend::On, 120000);
        } else if (a[0] == "apps") {
            QStringList names;
            for (int i = 0; i < backend_.apps()->count(); i++) {
                const QModelIndex x = backend_.apps()->index(i);
                names << QString("%1=%2%3").arg(x.data(AppsModel::PackageRole).toString(), x.data().toString(),
                                               x.data(AppsModel::IconRole).toString().isEmpty() ? " (no icon)" : "");
            }
            r = QString::number(names.size()) + ": " + names.join(", ");
        } else if (a[0] == "launch") {
            backend_.launch(rest);
        } else if (a[0] == "files") {
            backend_.sendFiles({QUrl::fromLocalFile(rest)});
            if (!QTest::qWaitFor([&] { return backend_.transferText().isEmpty(); }, 600000)) r = "TIMEOUT";
        } else if (a[0] == "uninstall") {
            backend_.uninstall(rest);
        } else if (a[0] == "key") {
            backend_.key(rest);
        } else if (a[0] == "rotate") {
            backend_.rotate();
        } else if (a[0] == "keys") {  // of the keyboard, by their Linux numbers
            QList<int> k;
            for (const QString& s : a.mid(1)) k << s.toInt();
            view_->tapKeys(k);
        } else if (a[0] == "mapping") {  // JSON of KeyMapping::toJson(), for the application in front
            backend_.setKeyMapping(QJsonDocument::fromJson(rest.toUtf8()).array().toVariantList());
            QTest::qWait(50);
            r = QString::number(view_->keyMapping().size());
        } else if (a[0] == "edit") {  // the editor of the key mapping opens
            view_->setMappingOn(false);
            QMetaObject::invokeMethod(android_->findChild<QObject*>("keyEditor"), "open");
        } else if (a[0] == "press" || a[0] == "release") {  // a key by its Linux number, as the keyboard sends it
            QKeyEvent e(a[0] == "press" ? QEvent::KeyPress : QEvent::KeyRelease, Qt::Key_unknown, Qt::NoModifier,
                        quint32(number(1) + 8), 0, 0);
            view_->forceActiveFocus();
            QCoreApplication::sendEvent(android_, &e);
            r = view_->isAiming() ? "aiming" : view_->isMappingOn() ? "mapping on" : "mapping off";
        } else if (a[0] == "tap" || a[0] == "drag") {
            const QPoint from = inWindow({number(1), number(2)});
            QTest::mousePress(android_, Qt::LeftButton, {}, from);
            if (a[0] == "drag") {
                const QPoint to = inWindow({number(3), number(4)});
                for (int i = 1; i <= 20; i++) QTest::mouseMove(android_, from + (to - from) * i / 20, 10);
                QTest::mouseRelease(android_, Qt::LeftButton, {}, to);
            } else {
                QTest::mouseRelease(android_, Qt::LeftButton, {}, from, 40);
            }
        } else if (a[0] == "copy") {
            android_->requestActivate();
            QTest::qWait(200);
            QGuiApplication::clipboard()->setText(rest);
            backend_.shareClipboard();
        } else if (a[0] == "clipboard") {
            r = QGuiApplication::clipboard()->text();
        } else if (a[0] == "shot") {  // Android's screen
            bool done = false;
            view_->grabScreen([&](const QImage& i) {
                done = true;
                r = QString("%1x%2 %3").arg(i.width()).arg(i.height()).arg(i.save(rest) ? "ok" : "NOT SAVED");
            });
            if (!QTest::qWaitFor([&] { return done; }, 5000)) r = "TIMEOUT";
        } else if (a[0] == "window") {
            android_->grabWindow().save(a.value(1));
            home_->grabWindow().save(a.value(2));
        } else if (a[0] == "wait") {
            QTest::qWait(int(number(1)));
        } else if (a[0] == "frames") {  // for so many milliseconds
            frames_ = 0;
            QTest::qWait(int(number(1)));
            r = QString("%1 per second").arg(frames_ * 1000.0 / number(1), 0, 'f', 1);
        } else if (a[0] == "state") {
            r = QString("phase %1, in front: %2, turned %3, screen %4x%5, %6, window %7x%8 %9")
                    .arg(int(backend_.phase())).arg(backend_.foreground()).arg(backend_.screenRotation())
                    .arg(view_->screenSize().width()).arg(view_->screenSize().height())
                    .arg(backend_.display()->frame().dmabuf ? "dmabuf" : "pixels")
                    .arg(android_->width()).arg(android_->height()).arg(view_->renderError());
        } else if (a[0] == "page") {  // of the home window, by its number
            home_->setProperty("page", int(number(1)));
        } else if (a[0] == "screen") {  // Android's screen: on, or off
            r = backend_.isScreenOn() ? "on" : "off";
        } else if (a[0] == "wake") {
            backend_.wake();
        } else if (a[0] == "tr") {  // the translation: tr status | tr apps | tr do WORDS | tr cache PKG | tr set PKG NAME [VALUE]
            Translation* tr = backend_.translation();
            const auto wait = [&] { QTest::qWaitFor([&] { return !tr->isBusy(); }, 120000); };
            if (a.value(1) == "status") {
                tr->refresh();
                QTest::qWait(300);
                QTest::qWaitFor([&] { return tr->isLoaded(); }, 30000);
                QTest::qWait(1500);
                QVariantMap st = tr->state();
                st["error"] = tr->error();
                st["unsupported"] = tr->isUnsupported();
                st["art"] = tr->artState();
                r = QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(st)).toJson(QJsonDocument::Compact));
            } else if (a.value(1) == "apps") {
                QJsonArray list;
                for (const QVariantMap& row : tr->apps()->rows()) {
                    QVariantMap v = row;
                    v.remove("iconSource");
                    list.append(QJsonObject::fromVariantMap(v));
                }
                r = QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
            } else if (a.value(1) == "do") {
                tr->command(a.mid(2));
                QTest::qWait(50);
                wait();
            } else if (a.value(1) == "art") {
                tr->compileApps();
                QTest::qWait(50);
                wait();
                r = tr->artState();
            } else if (a.value(1) == "cache") {
                tr->clearCache(a.value(2));
                QTest::qWait(50);
                wait();
            } else if (a.value(1) == "set") {
                tr->setOption(a.value(2), a.value(3), a.value(4));
                QTest::qWait(500);
            } else {
                r = "unknown command";
            }
        } else if (a[0] == "leave") {  // the machine goes on
            QCoreApplication::exit(0);
        } else {
            r = "unknown command";
        }
        print(QString("%1 ms  %2: %3").arg(t.elapsed()).arg(line, r));
    }

private:
    QPoint inWindow(QPointF p) const {
        const QSizeF s = view_->screenSize(), v = view_->size();
        const double k = qMin(v.width() / s.width(), v.height() / s.height());
        return view_->mapToScene({(v.width() - s.width() * k) / 2 + p.x() * k, (v.height() - s.height() * k) / 2 + p.y() * k})
            .toPoint();
    }

    Backend backend_;
    QQmlApplicationEngine engine_;
    QQuickWindow *home_ = nullptr, *android_ = nullptr;
    VmView* view_ = nullptr;
    int frames_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    prepareUi();
    QGuiApplication app(argc, argv);
    QGuiApplication::setQuitOnLastWindowClosed(false);
    if (argc != 2) return 2;
    auto d = std::make_unique<Driver>(QDir(QString::fromLocal8Bit(argv[1])).absolutePath());
    // A command waits in a loop of its own, so the next line must not start before it has ended.
    std::thread input([&] {
        for (std::string line; std::getline(std::cin, line);)
            QMetaObject::invokeMethod(d.get(), [&] { d->run(QString::fromStdString(line)); }, Qt::BlockingQueuedConnection);
        QMetaObject::invokeMethod(&app, [] { QCoreApplication::exit(0); });
    });
    input.detach();
    const int result = QGuiApplication::exec();
    d.reset();
    // The other thread still reads, and exit() would wait for the input that it has locked.
    std::_Exit(result);
}

#include "android_drive.moc"
