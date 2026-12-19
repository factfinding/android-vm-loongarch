// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <cstdio>

#include "appinfo.h"
#include "backend.h"
#include "singleinstance.h"
#include "ui.h"

int main(int argc, char** argv) {
    avm::prepareUi();
    QGuiApplication app(argc, argv);
    const QStringList arguments = app.arguments().mid(1);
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
    if (!instance.claim(arguments)) return 0;

    avm::Backend backend(paths);
    QQmlApplicationEngine engine;
    if (!avm::loadUi(&engine)) return 1;
    QObject::connect(&instance, &avm::SingleInstance::arguments, &backend, &avm::Backend::handleArguments);
    if (!arguments.isEmpty()) backend.handleArguments(arguments);
    return app.exec();
}
