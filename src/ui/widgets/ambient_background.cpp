#include "ui/widgets/ambient_background.h"

#include <QEvent>
#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <algorithm>

#include "ui/glass.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

// For fading edges: only a mask's opacity matters, not its colour.
QColor fadeMask(int alpha) {
    return QColor(0, 0, 0, alpha);
}

// A soft round pool of light: `colour` at its centre, fading to nothing at `radius`.
void paintLight(QPainter& painter, QPointF centre, qreal radius, const QColor& colour) {
    QRadialGradient light(centre, radius);
    light.setColorAt(0.0, colour);
    QColor mid = colour;
    mid.setAlphaF(colour.alphaF() * 0.45);
    light.setColorAt(0.45, mid);
    light.setColorAt(1.0, Qt::transparent);
    painter.fillRect(QRectF(centre.x() - radius, centre.y() - radius, 2 * radius, 2 * radius), light);
}

constexpr int kGlowSize = 18;  // how far the glow around a panel reaches
constexpr qreal kPanelRadius = 14;
constexpr int kFrostSteps = 5;  // halvings: the blur is about 2^5 = 32 px wide

// A soft blur, cheap enough to run once per window size: shrink the picture in halves
// (each step averages 2x2 pixels), then stretch it back smoothly. Then lift it a little,
// like light scattering inside frosted glass.
QPixmap frost(const QPixmap& picture) {
    QImage image = picture.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QSize full = image.size();
    for (int i = 0; i < kFrostSteps && image.width() > 8 && image.height() > 8; ++i) {
        image = image.scaled(image.size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    for (int i = 0; i < 2; ++i) {  // two smooth passes hide the stretching's seams
        image = image.scaled(image.size() * 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .scaled(image.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    image = image.scaled(full, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    {
        QPainter painter(&image);
        painter.setCompositionMode(QPainter::CompositionMode_Screen);
        painter.fillRect(image.rect(), glass::swatch("glass-scatter"));
    }
    QPixmap frosted = QPixmap::fromImage(image);
    frosted.setDevicePixelRatio(picture.devicePixelRatio());
    return frosted;
}

}  // namespace

AmbientBackground* AmbientBackground::instance_ = nullptr;

AmbientBackground::AmbientBackground(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);  // paints every pixel itself
    banner_ = QImage(":/images/banner.jpg");
    instance_ = this;
}

AmbientBackground::~AmbientBackground() {
    if (instance_ == this) {
        instance_ = nullptr;
    }
}

bool AmbientBackground::paintBackdrop(QPainter& painter, const QWidget* panel, const QPainterPath& shape) {
    AmbientBackground* background = instance_;
    if (background == nullptr || background->frosted_.isNull() || !background->isAncestorOf(panel)) {
        return false;
    }
    const qreal ratio = background->frosted_.devicePixelRatio();
    const QPoint at = panel->mapTo(background, QPoint(0, 0));
    painter.save();
    painter.setClipPath(shape, Qt::IntersectClip);
    painter.drawPixmap(QRectF(QPointF(0, 0), QSizeF(panel->size())), background->frosted_,
                       QRectF(QPointF(at) * ratio, QSizeF(panel->size()) * ratio));
    painter.restore();
    return true;
}

void AmbientBackground::setBannerRect(const QRect& rect) {
    if (rect != bannerRect_) {
        if (rect.size() != bannerRect_.size()) {
            bannerCache_ = QPixmap();
        }
        bannerRect_ = rect;
        invalidate();
    }
}

void AmbientBackground::addGlowPanel(QWidget* panel) {
    glowPanels_.push_back(panel);
    // The panel, and the widgets it sits in: a scroll area moves those, not the panel.
    for (QWidget* widget = panel; widget != nullptr && widget != this; widget = widget->parentWidget()) {
        widget->installEventFilter(this);
    }
    invalidateGlows();
}

void AmbientBackground::invalidate() {
    base_ = QPixmap();
    cache_ = QPixmap();
    update();
}

void AmbientBackground::invalidateGlows() {
    cache_ = QPixmap();
    update();
}

void AmbientBackground::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    invalidate();
}

bool AmbientBackground::eventFilter(QObject* watched, QEvent* event) {
    switch (event->type()) {
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::Hide:
        invalidateGlows();  // a glowing panel (or what holds it) moved, resized, appeared or went
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void AmbientBackground::paintEvent(QPaintEvent* event) {
    if (drawnAt_ != palette::generation()) {  // the theme changed: everything is drawn again
        drawnAt_ = palette::generation();
        cache_ = QPixmap();
        base_ = QPixmap();
        frosted_ = QPixmap();
        bannerCache_ = QPixmap();
    }
    if (cache_.size() != size() * devicePixelRatioF()) {
        cache_ = render();  // also makes frosted_
    }
    QPainter painter(this);
    painter.drawPixmap(event->rect(), cache_,
                       QRectF(QPointF(event->rect().topLeft()) * devicePixelRatioF(),
                              QSizeF(event->rect().size()) * devicePixelRatioF()));
}

QPixmap AmbientBackground::render() {
    if (base_.size() != size() * devicePixelRatioF()) {
        base_ = renderBase();
        frosted_ = frost(base_);  // what the glass shows: light and banner, frosted
    }
    QPixmap picture = base_;
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);

    // A soft blue glow around the visible part of each panel: layers of faint outlines, wider
    // and fainter as they go out. (A panel scrolled partly out of view glows only around what
    // shows; a glow around its hidden part would frame an empty, darker shape.)
    painter.setBrush(Qt::NoBrush);
    for (const QPointer<QWidget>& panel : glowPanels_) {
        if (panel.isNull() || !panel->isVisible() || !isAncestorOf(panel)) {
            continue;
        }
        const QRect shown = panel->visibleRegion().boundingRect();
        if (shown.isEmpty()) {
            continue;
        }
        const QRectF box(panel->mapTo(this, shown.topLeft()), shown.size());
        for (int step = 1; step <= kGlowSize; step += 2) {
            const qreal fade = 1.0 - qreal(step) / kGlowSize;
            painter.setPen(QPen(glass::tint(palette::kGlowBlue, 0.05 * fade * fade), 2.0));
            const QRectF ring = box.adjusted(-step, -step, step, step);
            painter.drawRoundedRect(ring, kPanelRadius + step, kPanelRadius + step);
        }
    }
    return picture;
}

QPixmap AmbientBackground::renderBase() {
    const qreal ratio = devicePixelRatioF();
    QPixmap picture(size() * ratio);
    picture.setDevicePixelRatio(ratio);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal w = width();
    const qreal h = height();

    // Deep navy, a little lighter towards the top.
    QLinearGradient base(0, 0, 0, h);
    base.setColorAt(0.0, QColor(palette::kBgDeep));
    base.setColorAt(1.0, QColor(palette::kBgMain));
    painter.fillRect(rect(), base);

    // Pools of light: the strongest up where the banner is, faint ones elsewhere.
    paintLight(painter, {w * 0.52, h * 0.10}, std::max(w, h) * 0.55, glass::tint(palette::kGlowBlue, 0.20));
    paintLight(painter, {w * 0.60, h * 0.04}, std::max(w, h) * 0.22, glass::tint(palette::kGlowCyan, 0.08));
    paintLight(painter, {w * 0.08, h * 0.06}, std::max(w, h) * 0.22, glass::tint(palette::kGlowBlue, 0.12));
    paintLight(painter, {w * 0.06, h * 0.98}, std::max(w, h) * 0.38, glass::tint(palette::kColorDeepBlue, 0.45));
    paintLight(painter, {w * 0.97, h * 0.50}, std::max(w, h) * 0.30, glass::tint(palette::kGlowBlue, 0.12));
    paintLight(painter, {w * 0.55, h * 1.02}, std::max(w, h) * 0.30, glass::tint(palette::kGlowBlue, 0.08));

    // The banner, its edges fading into the light.
    if (!bannerRect_.isEmpty() && !banner_.isNull()) {
        if (bannerCache_.isNull() || bannerCache_.size() != bannerRect_.size() * ratio) {
            bannerCache_ = bannerPicture(bannerRect_.size());
        }
        painter.drawPixmap(bannerRect_.topLeft(), bannerCache_);
    }

    return picture;
}

QPixmap AmbientBackground::bannerPicture(const QSize& size) const {
    const qreal ratio = devicePixelRatioF();
    QImage picture(size * ratio, QImage::Format_ARGB32_Premultiplied);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    // Crop to fill: scale so the image covers the area. Keep its upper part in view: the sky
    // and the glowing arc at the top (behind the search box), the peaks lower down.
    const QSizeF area(size);
    const qreal scale = std::max(area.width() / banner_.width(), area.height() / banner_.height());
    const QSizeF drawn(banner_.width() * scale, banner_.height() * scale);
    const QPointF at((area.width() - drawn.width()) / 2, (area.height() - drawn.height()) * 0.18);
    painter.drawImage(QRectF(at, drawn), banner_);

    // Fade the edges: keep only as much of each pixel as both fades allow.
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    QLinearGradient across(0, 0, area.width(), 0);
    across.setColorAt(0.0, Qt::transparent);
    across.setColorAt(0.16, fadeMask(255));
    across.setColorAt(0.80, fadeMask(255));
    across.setColorAt(1.0, Qt::transparent);
    painter.fillRect(QRectF(QPointF(0, 0), area), across);
    QLinearGradient down(0, 0, 0, area.height());
    down.setColorAt(0.0, Qt::transparent);
    down.setColorAt(0.30, fadeMask(200));
    down.setColorAt(0.62, fadeMask(255));
    down.setColorAt(1.0, Qt::transparent);
    painter.fillRect(QRectF(QPointF(0, 0), area), down);

    // Darken the left a little, where "My Vault" sits, so the text reads clearly.
    painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    QLinearGradient shade(0, 0, area.width() * 0.50, 0);
    shade.setColorAt(0.0, glass::tint(palette::kBgMain, 0.75));
    shade.setColorAt(0.55, glass::tint(palette::kBgMain, 0.45));
    shade.setColorAt(1.0, Qt::transparent);
    painter.fillRect(QRectF(QPointF(0, 0), area), shade);
    if (palette::theme() == palette::Theme::Light) {
        // The picture is a night sky: in the light theme a pale veil over it keeps it a soft,
        // light picture, so no dark patch shows through the top of the panels (M17).
        painter.fillRect(QRectF(QPointF(0, 0), area), glass::tint(palette::kBgMain, 0.78));
    }
    painter.end();
    return QPixmap::fromImage(picture);
}

}  // namespace vault::ui
