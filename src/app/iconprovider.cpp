// SPDX-License-Identifier: GPL-3.0-or-later

#include "iconprovider.h"

#include <QColor>
#include <QFile>
#include <QPainter>
#include <QSvgRenderer>

namespace avm {

QImage IconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    const QStringList parts = id.split(u'/');
    QFile f(QStringLiteral(":/qt/qml/AndroidVm/icons/%1.svg").arg(parts.value(0)));
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning("no icon %s", qPrintable(id));
        return {};
    }
    const QColor color(u'#' + parts.value(1));
    QSvgRenderer svg(f.readAll().replace("currentColor", color.name(QColor::HexRgb).toLatin1()));
    QImage image(requestedSize.isEmpty() ? QSize(24, 24) : requestedSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setOpacity(color.alphaF());
    svg.render(&p);
    p.end();
    if (size) *size = image.size();
    return image;
}

QIcon IconProvider::appIcon() {
    QIcon icon;
    for (int side : {16, 24, 32, 48, 64, 128, 256}) {
        const QImage i = IconProvider().requestImage(QStringLiteral("app/000000"), nullptr, {side, side});
        icon.addPixmap(QPixmap::fromImage(i));
    }
    return icon;
}

}  // namespace avm
