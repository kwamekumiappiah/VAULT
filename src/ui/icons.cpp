#include "ui/icons.h"

#include <QByteArray>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QRectF>
#include <QSize>
#include <QSvgRenderer>
#include <QtGlobal>

#include "ui/palette.h"

namespace vault::ui {

namespace {

QByteArray loadSvg(const QString& name) {
    QFile file(":/icons/" + name + ".svg");
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("VAULT: icon not found: %s", qPrintable(name));
        return {};
    }
    return file.readAll();
}

}  // namespace

QPixmap iconPixmap(const QString& name, const QColor& color, int size) {
    static QHash<QString, QPixmap> cache;

    // Device pixel ratio: real screen pixels per layout pixel (1.25 at 125% scaling, etc.).
    const qreal dpr = qGuiApp != nullptr ? qGuiApp->devicePixelRatio() : 1.0;
    const QString key = QString("%1|%2|%3|%4").arg(name, color.name()).arg(size).arg(dpr);
    if (const auto it = cache.constFind(key); it != cache.constEnd()) {
        return *it;
    }

    QByteArray svg = loadSvg(name);
    if (svg.isEmpty()) {
        return {};
    }
    // Lucide icons draw with "currentColor"; swap in the palette colour we want.
    svg.replace("currentColor", color.name().toUtf8());

    QSvgRenderer renderer(svg);
    QPixmap pixmap(QSize(size, size) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    {
        QPainter painter(&pixmap);
        renderer.render(&painter, QRectF(0, 0, size, size));
    }

    cache.insert(key, pixmap);
    return pixmap;
}

QIcon icon(const QString& name, const QColor& color, int size) {
    QIcon result;
    result.addPixmap(iconPixmap(name, color, size), QIcon::Normal);
    result.addPixmap(iconPixmap(name, QColor(palette::kTextDisabled), size), QIcon::Disabled);
    return result;
}

}  // namespace vault::ui
