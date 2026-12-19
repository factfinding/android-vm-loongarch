// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QIcon>
#include <QQuickImageProvider>

namespace avm {

// image://icon/<name>/<rrggbb>: a drawing of the program in one colour, sharp in every size
class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
    // The program's own, in the usual sizes
    static QIcon appIcon();
};

}  // namespace avm
