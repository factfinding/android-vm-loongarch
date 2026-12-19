// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtPlugin>

#include "appinfo.h"
#include "iconprovider.h"

Q_IMPORT_PLUGIN(AndroidVmPlugin)

namespace avm {

void prepareUi() {
    // Android's picture comes as a buffer of the GPU, which only OpenGL over EGL can take.
    if (!qEnvironmentVariableIsSet("QT_XCB_GL_INTEGRATION")) qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QCoreApplication::setApplicationName(QString::fromLatin1(kAppId));
    QCoreApplication::setApplicationVersion(QStringLiteral(AVM_VERSION));
    QGuiApplication::setApplicationDisplayName(QString::fromUtf8(kAppName));
    QGuiApplication::setDesktopFileName(QString::fromLatin1(kAppId));
}

bool loadUi(QQmlApplicationEngine* engine) {
    QGuiApplication::setWindowIcon(IconProvider::appIcon());
    engine->addImageProvider(QStringLiteral("icon"), new IconProvider);
    engine->loadFromModule("AndroidVm", "Main");
    return !engine->rootObjects().isEmpty();
}

}  // namespace avm
