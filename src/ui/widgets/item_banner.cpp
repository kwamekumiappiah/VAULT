#include "ui/widgets/item_banner.h"

#include <algorithm>
#include <vector>

#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QVariantAnimation>

#include "core/banner_colours.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/services/site_icon_service.h"

namespace vault::ui {

namespace {

constexpr qreal kRadius = 14.0;  // the card's corners (makeGlass's default)

// The logo's main colours as QColors (empty: a colourless logo).
std::vector<QColor> logoColours(const QPixmap& icon) {
    const QImage image = icon.toImage().convertToFormat(QImage::Format_RGBA8888);
    std::vector<unsigned char> pixels;
    pixels.reserve(static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height()) * 4);
    for (int y = 0; y < image.height(); ++y) {
        const uchar* line = image.constScanLine(y);
        pixels.insert(pixels.end(), line, line + image.width() * 4);  // line by line: lines may be padded
    }
    std::vector<QColor> colours;
    for (const core::banner::Rgb& c : core::banner::main_colours(pixels.data(), pixels.size() / 4)) {
        colours.emplace_back(c.r, c.g, c.b);
    }
    return colours;
}

QColor withAlpha(QColor colour, qreal alpha) {
    colour.setAlphaF(static_cast<float>(alpha));
    return colour;
}

}  // namespace

ItemBanner::ItemBanner(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    switch_ = new QVariantAnimation(this);
    switch_->setDuration(motion::kNormal);
    switch_->setEasingCurve(motion::easing());
    switch_->setStartValue(0.0);
    switch_->setEndValue(1.0);
    connect(switch_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        switchProgress_ = value.toReal();
        update();
    });
    connect(switch_, &QVariantAnimation::finished, this, [this] {
        previous_ = QPixmap();
        switchProgress_ = 1.0;
        update();
    });
    if (SiteIconService* icons = SiteIconService::instance()) {
        connect(icons, &SiteIconService::iconsChanged, this, [this] {
            if (hasEntry_ && !website_.isEmpty()) {
                update();  // a logo arrived, fades in, or icons were switched off
            }
        });
    }
}

void ItemBanner::setEntry(const QString& title, const QString& website) {
    if (hasEntry_ && title == title_ && website == website_) {
        return;
    }
    // Another item: its banner cross-fades in over the last one.
    if (hasEntry_ && motion::enabled() && isVisible()) {
        previous_ = current();
        switchProgress_ = 0.0;
        switch_->stop();
        switch_->start();
    }
    title_ = title;
    website_ = website;
    hasEntry_ = true;
    update();
}

void ItemBanner::clearEntry() {
    switch_->stop();
    previous_ = QPixmap();
    switchProgress_ = 1.0;
    title_.clear();
    website_.clear();
    hasEntry_ = false;
    letter_ = Cached{};
    logo_ = Cached{};
    update();
}

void ItemBanner::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    update();
}

QPixmap ItemBanner::current() const {
    const SiteIconService* icons = SiteIconService::instance();
    qreal iconFade = 1.0;
    const QPixmap icon = icons != nullptr ? icons->iconFor(website_, 0, &iconFade) : QPixmap();
    qreal pictureFade = 1.0;
    const QPixmap picture = icons != nullptr ? icons->bannerFor(website_, &pictureFade) : QPixmap();

    // The colour banner (letter, or the logo's once it has faded in), then the site's own
    // picture over it when there is one.
    QPixmap result;
    if (icon.isNull() || iconFade <= 0.0) {
        result = banner(QPixmap(), QPixmap(), letter_);
    } else if (iconFade >= 1.0) {
        result = banner(icon, QPixmap(), logo_);
    } else {
        result = banner(QPixmap(), QPixmap(), letter_);
        QPainter painter(&result);
        painter.setOpacity(iconFade);
        painter.drawPixmap(0, 0, banner(icon, QPixmap(), logo_));
    }
    if (!picture.isNull() && pictureFade > 0.0) {
        if (pictureFade >= 1.0) {
            return banner(QPixmap(), picture, picture_);
        }
        QPainter painter(&result);
        painter.setOpacity(pictureFade);
        painter.drawPixmap(0, 0, banner(QPixmap(), picture, picture_));
    }
    return result;
}
void ItemBanner::paintEvent(QPaintEvent* /*event*/) {
    if (!hasEntry_ || width() <= 0 || height() <= 0) {
        return;
    }
    QPainter painter(this);
    if (!previous_.isNull() && switchProgress_ < 1.0) {
        painter.setOpacity(1.0 - switchProgress_);
        painter.drawPixmap(0, 0, previous_);
        painter.setOpacity(switchProgress_);
    }
    painter.drawPixmap(0, 0, current());
}

QPixmap ItemBanner::banner(const QPixmap& icon, const QPixmap& picture, Cached& cache) const {
    const qreal ratio = devicePixelRatioF();
    const QString key = QString("%1|%2|%3x%4|%5|%6|")
                            .arg(title_, website_)
                            .arg(width())
                            .arg(height())
                            .arg(icon.isNull() ? qint64(0) : icon.cacheKey())
                            .arg(picture.isNull() ? qint64(0) : picture.cacheKey()) +
                        QString::number(ratio) + '|' + QString::number(palette::generation());  // a theme switch: drawn again
    if (cache.key == key) {
        return cache.pixmap;
    }

    const QRectF area(0, 0, width(), height());
    QPixmap pixmap((area.size() * ratio).toSize());
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    // The card's rounded top corners (the bottom fades out anyway).
    QPainterPath card;
    card.addRoundedRect(area.adjusted(1, 1, -1, kRadius), kRadius - 1, kRadius - 1);
    painter.setClipPath(card);
    const qreal band = std::max<qreal>(1.0, area.height() - ItemBanner::kFadeBelow);  // the header's height
    const QColor shade(palette::kBgPanel);

    if (!picture.isNull()) {
        // The site's own picture across the whole top, sharp (scaled once to the exact size,
        // filling the area and cut to it from the middle).
        const QSize device = (area.size() * ratio).toSize();
        const QPixmap filled = picture.scaled(device, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const QRect from((filled.width() - device.width()) / 2, (filled.height() - device.height()) / 2,
                         device.width(), device.height());
        painter.drawPixmap(area, filled, QRectF(from));
        // Darker on the left, so the logo, title and description stay easy to read.
        QLinearGradient readable(area.topLeft(), area.topRight());
        readable.setColorAt(0.0, withAlpha(shade, 0.97));
        readable.setColorAt(0.35, withAlpha(shade, 0.90));
        readable.setColorAt(0.65, withAlpha(shade, 0.62));
        readable.setColorAt(1.0, withAlpha(shade, 0.30));
        painter.fillRect(area, readable);
    } else {
        std::vector<QColor> colours = icon.isNull() ? std::vector<QColor>{} : logoColours(icon);
        if (colours.empty()) {
            colours = {monogramColour(title_)};
        }
        const QColor first = colours.front();
        const QColor second = colours.size() > 1 ? colours[1] : first;

        // The colour across the whole top: strongest on the right, fading as it reaches the logo
        // on the left (never to nothing, so it reads as one band from edge to edge).
        QLinearGradient wash(area.topRight(), area.topLeft());
        wash.setColorAt(0.0, withAlpha(second, 0.55));
        wash.setColorAt(0.35, withAlpha(first, 0.42));
        wash.setColorAt(0.7, withAlpha(first, 0.24));
        wash.setColorAt(1.0, withAlpha(first, 0.08));
        painter.fillRect(area, wash);

        // A glow of light on the right.
        QRadialGradient glow(QPointF(area.right() - band * 0.9, band * 0.55), band * 2.2);
        glow.setColorAt(0.0, withAlpha(second.lighter(130), 0.40));
        glow.setColorAt(1.0, withAlpha(second, 0.0));
        painter.fillRect(area, glow);

        // The logo as a pattern across the banner: small, sharp copies (never larger than the
        // logo really is) in slanted rows, clearest on the right and fading out towards the logo.
        if (!icon.isNull()) {
            const qreal side = std::min<qreal>(band * 0.42, icon.width() / ratio);
            QPixmap tile = icon.scaled(QSize(qRound(side * ratio), qRound(side * ratio)), Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation);
            tile.setDevicePixelRatio(ratio);
            const qreal step = side * 1.9;
            int row = 0;
            for (qreal y = -side * 0.5; y < area.bottom(); y += step * 0.62, ++row) {
                for (qreal x = area.right() - side - (row % 2) * step * 0.5; x > -side; x -= step) {
                    const qreal reach = std::clamp(x / area.width(), 0.0, 1.0);  // 1 at the right edge
                    const qreal opacity = 0.34 * reach * reach;
                    if (opacity < 0.02) {
                        continue;
                    }
                    painter.setOpacity(opacity);
                    painter.drawPixmap(QPointF(x, y), tile);
                }
            }
            painter.setOpacity(1.0);
        }
    }

    // Diagonal glass light from the top right, like the streaks in the design.
    const QColor light(palette::kTextOnAccent);  // white light, in both themes
    for (int i = 0; i < 4; ++i) {
        const qreal x = area.width() * (0.42 + 0.16 * i);
        const qreal thick = area.width() * (0.035 + 0.012 * (i % 2));
        QPainterPath streak;
        streak.moveTo(x, area.top());
        streak.lineTo(x + thick, area.top());
        streak.lineTo(x + thick - area.height() * 0.9, area.bottom());
        streak.lineTo(x - area.height() * 0.9, area.bottom());
        streak.closeSubpath();
        painter.fillPath(streak, withAlpha(light, 0.035 + 0.02 * (i % 2)));
    }

    // Fade out towards the tabs: full strength behind the header, then it melts into the card.
    painter.setClipping(false);
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    QLinearGradient fadeOut(area.topLeft(), area.bottomLeft());
    fadeOut.setColorAt(0.0, light);
    fadeOut.setColorAt(std::clamp(band / area.height() * 0.85, 0.0, 1.0), light);
    fadeOut.setColorAt(1.0, withAlpha(light, 0.0));
    painter.fillRect(area, fadeOut);
    painter.end();

    cache.key = key;
    cache.pixmap = pixmap;
    return pixmap;
}
}  // namespace vault::ui
