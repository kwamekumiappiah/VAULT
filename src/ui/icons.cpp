#include "ui/icons.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QLabel>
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

// What an icon was drawn from, for recolouring it when the theme changes (M17): its name, the
// palette name of its colour (whose value changes with the theme) and its size. Keyed by the
// picture's cacheKey(), which every copy of a QPixmap or QIcon shares.
struct Drawn {
    QString name;
    const char* const* colour = nullptr;
    int size = 0;
    const char* const* disabled = &palette::kTextDisabled;  // an icon's greyed-out colour
};

QHash<qint64, Drawn>& pixmapsDrawn() {
    static QHash<qint64, Drawn> drawn;
    return drawn;
}

QHash<qint64, Drawn>& iconsDrawn() {
    static QHash<qint64, Drawn> drawn;
    return drawn;
}

const char* const* paletteNameOf(const QColor& color) {
    if (color.alpha() != 255) {
        return nullptr;  // a see-through mix isn't a palette colour: left as it is
    }
    const QByteArray hex = color.name().toLatin1();
    return palette::nameOf(hex.constData());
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
    if (const char* const* named = paletteNameOf(color)) {
        pixmapsDrawn().insert(pixmap.cacheKey(), Drawn{name, named, size});
    }
    return pixmap;
}

QIcon icon(const QString& name, const QColor& color, int size) {
    return icon(name, color, size, &palette::kTextDisabled);
}

QIcon icon(const QString& name, const QColor& color, int size, const char* const* disabledColour) {
    QIcon result;
    result.addPixmap(iconPixmap(name, color, size), QIcon::Normal);
    result.addPixmap(iconPixmap(name, QColor(*disabledColour), size), QIcon::Disabled);
    if (const char* const* named = paletteNameOf(color)) {
        iconsDrawn().insert(result.cacheKey(), Drawn{name, named, size, disabledColour});
    }
    return result;
}

void recolourIcons() {
    const QHash<qint64, Drawn> pixmaps = pixmapsDrawn();  // copies: drawing again adds entries
    const QHash<qint64, Drawn> icons = iconsDrawn();
    for (QWidget* widget : QApplication::allWidgets()) {
        if (auto* label = qobject_cast<QLabel*>(widget)) {
            const QPixmap shown = label->pixmap();
            if (!shown.isNull()) {
                if (const auto it = pixmaps.constFind(shown.cacheKey()); it != pixmaps.constEnd()) {
                    label->setPixmap(iconPixmap(it->name, QColor(*it->colour), it->size));
                }
            }
        }
        if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
            if (const auto it = icons.constFind(button->icon().cacheKey()); it != icons.constEnd()) {
                button->setIcon(icon(it->name, QColor(*it->colour), it->size, it->disabled));
            }
        }
        for (QAction* action : widget->actions()) {  // e.g. the lock in a password box
            if (const auto it = icons.constFind(action->icon().cacheKey()); it != icons.constEnd()) {
                action->setIcon(icon(it->name, QColor(*it->colour), it->size, it->disabled));
            }
        }
    }
}

}  // namespace vault::ui
