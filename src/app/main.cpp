// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QThread>
#include <cstdio>

#include "appinfo.h"
#include "appupdater.h"
#include "backend.h"
#include "singleinstance.h"
#include "ui.h"

int main(int argc, char** argv) {
    avm::prepareUi();
    QGuiApplication app(argc, argv);
    QStringList arguments = app.arguments().mid(1);
    if (arguments.contains(QStringLiteral("--version"))) {
        printf("%s %s\n", avm::kAppId, AVM_VERSION);
        return 0;
    }
    if (arguments.contains(QStringLiteral("--help"))) {
        printf("%s [--launch PACKAGE] [FILE.apk | FILE]...\n", avm::kAppId);
        return 0;
    }

    const avm::Paths paths = avm::Paths::standard();
    if (!paths.create()) {
        fprintf(stderr, "cannot write to %s or %s\n", qPrintable(paths.data), qPrintable(paths.runtime));
        return 1;
    }
    avm::SingleInstance instance(paths.runtime + QStringLiteral("/app"));
    // From the button for a new version: the old one is still ending.
    if (arguments.removeAll(QStringLiteral("--restart"))) {
        for (int i = 0; i < 100 && instance.othersRunning(); i++) QThread::msleep(100);
    }
    // A new version of the program waits beside it.
    QString updateFailure;
    if (!instance.othersRunning() && avm::AppUpdater::applyStaged(paths, arguments, &updateFailure)) return 0;
    if (!instance.claim(arguments)) return 0;

    avm::Backend backend(paths);
    if (!updateFailure.isEmpty()) backend.tellLater(updateFailure);
    QQmlApplicationEngine engine;
    if (!avm::loadUi(&engine)) return 1;
    avm::AppUpdater::confirmStarted(paths);
    QObject::connect(&instance, &avm::SingleInstance::arguments, &backend, &avm::Backend::handleArguments);
    if (!arguments.isEmpty()) backend.handleArguments(arguments);
    return app.exec();
}
