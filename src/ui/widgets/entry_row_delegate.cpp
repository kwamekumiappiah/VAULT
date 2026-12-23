#include "ui/widgets/entry_row_delegate.h"
#include "ui/text.h"

#include <QAbstractItemView>
#include <QCursor>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QVariantAnimation>
#include <algorithm>

#include "ui/entry_list_model.h"
#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/theme.h"

namespace vault::ui {

namespace {

// Measured from docs/design/reference/vault-main.png (list card at 505 px wide).
constexpr int kRowHeight = 72;      // a 64 px card plus 8 px between cards
constexpr int kHeadingHeight = 34;  // a grouped search's section heading ("In notes  2")
constexpr qreal kInsetX = 4;        // the card sits 4 px in from each side: room for the glow
constexpr qreal kInsetY = 4;
constexpr int kMonogram = 44;
constexpr qreal kPadLeft = 16;      // card edge to monogram
constexpr qreal kTextGap = 20;      // monogram to text
constexpr int kButton = 32;         // star and "⋯" hot spots
constexpr qreal kMenuFromRight = 27;  // the "⋯" centre, from the card's right edge
constexpr qreal kStarToMenu = 37;   // star centre to "⋯" centre
constexpr int kStarSide = 22;
constexpr int kChipHeight = 30;     // a full pill
constexpr int kChipIcon = 16;
constexpr qreal kChipColumn = 0.5;  // chips start half way along the card, in one column
constexpr int kMinTextWidth = 120;  // narrower than this with the chip: the chip is left out
constexpr qreal kPopScale = 1.35;   // the star grows to this when clicked, then settles

// The hot spot under the mouse, so it can be drawn highlighted.
bool hovered(const QStyleOptionViewItem& option, const QRectF& spot) {
    const auto* view = qobject_cast<const QAbstractItemView*>(option.widget);
    if (view == nullptr) {
        return false;
    }
    const QPoint mouse = view->viewport()->mapFromGlobal(QCursor::pos());
    return spot.contains(mouse);
}

}  // namespace

namespace {

// Soft marks behind the matched letters of `full`, drawn as it is shown (`shown`: maybe cut
// with "..."). `marks`: QPoint(first, count) in `full`. Marks past the cut are left out.
void paintMarks(QPainter& painter, const QRectF& rect, const QString& full, const QString& shown,
                const QFontMetrics& metrics, const QVariantList& marks) {
    if (marks.isEmpty() || shown.isEmpty()) {
        return;
    }
    const bool cut = shown != full;
    const int visible = cut ? std::max(0, static_cast<int>(shown.size()) - 1) : static_cast<int>(full.size());
    QColor fill(palette::kGlowCyan);
    fill.setAlphaF(0.28F);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    for (const QVariant& value : marks) {
        const QPoint mark = value.toPoint();
        const int first = mark.x();
        const int last = std::min(mark.x() + mark.y(), visible);
        if (first >= last) {
            continue;
        }
        const qreal x0 = rect.left() + metrics.horizontalAdvance(full.left(first));
        const qreal x1 = rect.left() + metrics.horizontalAdvance(full.left(last));
        const qreal height = metrics.height();
        const qreal y = rect.center().y() - height / 2;
        painter.drawRoundedRect(QRectF(x0 - 1, y, x1 - x0 + 2, height), 3, 3);
    }
    painter.restore();
}

}  // namespace

EntryRowDelegate::EntryRowDelegate(QObject* parent)
    : QStyledItemDelegate(parent), slide_(new QVariantAnimation(this)), flash_(new QVariantAnimation(this)),
      pop_(new QVariantAnimation(this)) {
    flash_->setDuration(motion::kShowpiece);
    flash_->setStartValue(0.0);
    flash_->setEndValue(1.0);
    flash_->setEasingCurve(motion::easing());
    connect(flash_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        flashProgress_ = value.toReal();
        if (QAbstractItemView* list = view(); list != nullptr) {
            list->viewport()->update();
        }
    });
    connect(flash_, &QVariantAnimation::finished, this, [this] {
        flashProgress_ = 1.0;
        flashId_ = 0;
        if (QAbstractItemView* list = view(); list != nullptr) {
            list->viewport()->update();
        }
    });

    slide_->setDuration(motion::kNormal);
    slide_->setStartValue(0.0);
    slide_->setEndValue(1.0);
    slide_->setEasingCurve(motion::easing());
    connect(slide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        slideProgress_ = value.toReal();
        if (slideCover_ != nullptr) {
            slideCover_->move(slideFromPos_ + (slideToPos_ - slideFromPos_) * slideProgress_);
        }
        if (QAbstractItemView* list = view(); list != nullptr) {
            list->viewport()->update();
        }
    });
    connect(slide_, &QVariantAnimation::finished, this, [this] {
        slideProgress_ = 1.0;
        slideFrom_.clear();
        slideId_ = 0;
        if (slideCover_ != nullptr) {
            slideCover_->hide();
        }
        if (QAbstractItemView* list = view(); list != nullptr) {
            list->viewport()->update();
        }
    });

    pop_->setDuration(motion::kEmphasis);
    pop_->setStartValue(1.0);
    pop_->setKeyValueAt(0.4, kPopScale);
    pop_->setEndValue(1.0);
    connect(pop_, &QVariantAnimation::valueChanged, this, [this](const QVariant& scale) {
        popScale_ = scale.toReal();
        if (auto* view = qobject_cast<QAbstractItemView*>(this->parent()); view != nullptr) {
            view->viewport()->update();
        }
    });
}

EntryRowDelegate::Parts EntryRowDelegate::layoutFor(const QRect& rect, const QString& chipText,
                                                    const QFont& chipFont) const {
    Parts parts;
    parts.card = QRectF(rect).adjusted(kInsetX, kInsetY, -kInsetX, -kInsetY);
    const qreal midY = parts.card.center().y();
    parts.monogram = QRectF(parts.card.left() + kPadLeft, midY - kMonogram / 2.0, kMonogram, kMonogram);
    const qreal menuX = parts.card.right() - kMenuFromRight;
    parts.menu = QRectF(menuX - kButton / 2.0, midY - kButton / 2.0, kButton, kButton);
    parts.star = parts.menu.translated(-kStarToMenu, 0);
    const qreal textLeft = parts.monogram.right() + kTextGap;
    qreal textRight = parts.star.left() - 8;
    if (!chipText.isEmpty()) {
        // Chips line up in a column half way along the card; a long name is cut with "…".
        const qreal column = std::max(parts.card.left() + parts.card.width() * kChipColumn, textLeft + kMinTextWidth);
        const qreal room = parts.star.left() - 8 - column;
        const QFontMetrics metrics(chipFont);
        const qreal wanted = 12 + kChipIcon + 8 + metrics.horizontalAdvance(chipText) + 14;
        if (room >= wanted) {
            parts.chip = QRectF(column, midY - kChipHeight / 2.0, wanted, kChipHeight);
        } else if (room >= kChipHeight) {
            // The whole name doesn't fit: a round chip with just the icon (the name is in its
            // tooltip and in the detail panel). Never a cut-off "Ga...".
            parts.chip = QRectF(column, midY - kChipHeight / 2.0, kChipHeight, kChipHeight);
            parts.chipIconOnly = true;
        }
        if (!parts.chip.isEmpty()) {
            textRight = column - 12;
        }
    }
    parts.text = QRectF(textLeft, parts.card.top(), std::max<qreal>(0, textRight - textLeft), parts.card.height());
    return parts;
}

void EntryRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    if (index.data(EntryListModel::IsHeaderRole).toBool()) {
        // A section heading: "In notes" in sky blue, its count in a small badge, and a faint
        // line to the right edge.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRectF area = QRectF(option.rect).adjusted(kInsetX + 8, 6, -kInsetX - 8, -2);
        const QFont font = uiFont(type::kCaption);
        const QFontMetrics metrics(font);
        const QString text = index.data(EntryListModel::HeaderTextRole).toString();
        painter->setFont(font);
        painter->setPen(QColor(palette::kColorSky));
        const qreal textWidth = metrics.horizontalAdvance(text);
        painter->drawText(QRectF(area.left(), area.top(), textWidth + 1, area.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
        const QString count = QString::number(index.data(EntryListModel::HeaderCountRole).toInt());
        const qreal badgeWidth = metrics.horizontalAdvance(count) + 14;
        const QRectF badge(area.left() + textWidth + 8, area.center().y() - 9, badgeWidth, 18);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(palette::kColorDeepBlue));
        painter->drawRoundedRect(badge, 9, 9);
        painter->setPen(QColor(palette::kColorSky));
        painter->drawText(badge, Qt::AlignCenter, count);
        QColor line(palette::kBorderDefault);
        painter->setPen(QPen(line, 1));
        const qreal y = area.center().y();
        if (badge.right() + 10 < area.right()) {
            painter->drawLine(QPointF(badge.right() + 10, y), QPointF(area.right(), y));
        }
        painter->restore();
        return;
    }
    const QString title = index.data(EntryListModel::TitleRole).toString();
    const QString domain = index.data(EntryListModel::DomainRole).toString();
    const QString chipText = index.data(EntryListModel::CategoryNameRole).toString();
    const QString chipIcon = index.data(EntryListModel::CategoryIconRole).toString();
    const bool favorite = index.data(EntryListModel::FavoriteRole).toBool();
    const qlonglong id = index.data(EntryListModel::IdRole).toLongLong();
    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const bool hover = (option.state & QStyle::State_MouseOver) != 0;
    // The keyboard cursor: the row the arrow keys moved to, while it isn't the chosen one.
    // (After a click or Enter the cursor and the chosen row are the same, so no outline.)
    const auto* listView = qobject_cast<const QAbstractItemView*>(option.widget);
    const bool cursor = !selected && listView != nullptr && listView->currentIndex() == index;
    const bool sliding = slideProgress_ < 1.0;
    if (sliding && id == slideId_ && option.widget != nullptr) {
        return;  // the moved row is drawn by its travelling picture until it lands
    }

    const QFont chipFont = uiFont(type::kNav);
    const Parts parts = layoutFor(option.rect, chipText, chipFont);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    // Everything is drawn inside the list's visible area with rounded corners, so a card cut
    // off at the top or bottom edge still shows rounded corners there. The frame follows the
    // cards' own corners 3 px further out (radius 12 + 3), so whole cards are never trimmed.
    if (const auto* list = qobject_cast<const QAbstractItemView*>(option.widget); list != nullptr) {
        QPainterPath frame;
        const QRectF visible = QRectF(list->viewport()->rect()).adjusted(kInsetX - 3, kInsetY - 3, 3 - kInsetX, 3 - kInsetY);
        frame.addRoundedRect(visible, 15, 15);
        painter->setClipPath(frame, Qt::IntersectClip);
    }

    // While rows slide after a move, each glides from its old place; a row the moved one is
    // passing over fades by how much of it is covered (steeply, so no slivers show through).
    if (sliding && option.widget != nullptr) {
        const qreal dy = slideFrom_.value(id, 0.0) * (1.0 - slideProgress_);
        painter->translate(0, dy);
        if (slideCover_ != nullptr && slideCover_->isVisible()) {
            const QRectF mine = parts.card.translated(0, dy);
            const QRectF cover = QRectF(slideCover_->geometry()).adjusted(kInsetX, kInsetY, -kInsetX, -kInsetY);
            const qreal covered = std::max<qreal>(0, std::min(mine.bottom(), cover.bottom()) - std::max(mine.top(), cover.top()));
            painter->setOpacity(std::max<qreal>(0, 1.0 - 2.5 * covered / mine.height()));
        }
    }
    if (id == draggedId_ && option.widget != nullptr) {
        painter->setOpacity(0.35);  // its picture follows the mouse; this is where it was
    }
    // A row just added fades in during the first part of its flash.
    const qreal flash = (id == flashId_ && option.widget != nullptr) ? flashProgress_ : 1.0;
    if (flash < 1.0) {
        painter->setOpacity(painter->opacity() * std::min<qreal>(1.0, flash / 0.4));
    }

    // The card is a frosted layer on the glass list card (see-through, so the light behind
    // shows). Hover and the keyboard cursor make it more opaque (the cursor adds a dashed cyan
    // outline). The chosen row is see-through blue with a bright blue outline that glows.
    const QColor base = glass::swatch("glass-inner");
    const QColor blue(palette::kColorPrimary);
    QColor fill = hover || cursor ? glass::swatch("glass-hover") : base;
    QPen edge(glass::swatch("glass-line"), 1.0);
    const QRectF card = parts.card.adjusted(0.75, 0.75, -0.75, -0.75);
    if (selected) {
        fill = glass::tint(palette::kColorPrimary, 0.20);
        edge = QPen(blue, 1.5);
        painter->setBrush(Qt::NoBrush);
        const qreal glow[] = {0.30, 0.16, 0.07};  // rings fading outwards (stays inside the row)
        for (int ring = 0; ring < 3; ++ring) {
            QColor halo = blue;
            halo.setAlphaF(static_cast<float>(glow[ring]));
            painter->setPen(QPen(halo, 1.5));
            const qreal grow = 1.2 * (ring + 1);
            painter->drawRoundedRect(card.adjusted(-grow, -grow, grow, grow), 12 + grow, 12 + grow);
        }
    } else if (cursor) {
        edge = QPen(QColor(palette::kColorCyan), 1.5, Qt::DashLine);
    }
    painter->setPen(edge);
    painter->setBrush(fill);
    painter->drawRoundedRect(card, 12, 12);
    if (flash < 1.0) {
        // "Here it is": a cyan wash and glow that fade out.
        QColor wash(palette::kColorCyan);
        wash.setAlphaF(static_cast<float>((1.0 - flash) * 0.18));
        painter->setPen(Qt::NoPen);
        painter->setBrush(wash);
        painter->drawRoundedRect(card, 12, 12);
        painter->setBrush(Qt::NoBrush);
        for (int ring = 0; ring < 3; ++ring) {
            QColor glow(palette::kColorCyan);
            glow.setAlphaF(static_cast<float>((1.0 - flash) * (0.6 - 0.18 * ring)));
            painter->setPen(QPen(glow, 1.5));
            const qreal grow = 1.2 * ring;
            painter->drawRoundedRect(card.adjusted(-grow, -grow, grow, grow), 12 + grow, 12 + grow);
        }
    }

    paintEntryIcon(*painter, parts.monogram, title, index.data(EntryListModel::WebsiteRole).toString());

    // Title over the website, each cut with "…" if it doesn't fit.
    const QFont titleFont = uiFont(type::kItem);
    const QFont domainFont = uiFont(type::kSecondary);
    const QFontMetrics titleMetrics(titleFont);
    const QFontMetrics domainMetrics(domainFont);
    const int width = static_cast<int>(parts.text.width());
    const qreal block = titleMetrics.height() + 2 + domainMetrics.height();
    const qreal top = parts.text.center().y() - block / 2;
    // While searching, the matched letters get a soft cyan mark behind them, and a match in a
    // field the row doesn't show says where it was ("Found in notes"), never what it found.
    const QRectF titleRect(parts.text.left(), top, width, titleMetrics.height());
    const QString titleShown = titleMetrics.elidedText(title, Qt::ElideRight, width);
    paintMarks(*painter, titleRect, title, titleShown, titleMetrics, index.data(EntryListModel::TitleMarksRole).toList());
    painter->setFont(titleFont);
    painter->setPen(QColor(palette::kTextPrimary));
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, titleShown);

    const QString foundIn = index.data(EntryListModel::FoundInRole).toString();
    const int foundWidth = foundIn.isEmpty() ? 0 : domainMetrics.horizontalAdvance(foundIn);
    const int gap = domain.isEmpty() || foundIn.isEmpty() ? 0 : domainMetrics.horizontalAdvance(Text::tr("  \u00B7  "));
    const int domainWidth = std::max(0, width - foundWidth - gap);
    const QRectF domainRect(parts.text.left(), top + titleMetrics.height() + 2, domainWidth, domainMetrics.height());
    const QString domainShown = domainMetrics.elidedText(domain, Qt::ElideRight, domainWidth);
    paintMarks(*painter, domainRect, domain, domainShown, domainMetrics, index.data(EntryListModel::DomainMarksRole).toList());
    painter->setFont(domainFont);
    painter->setPen(QColor(palette::kTextSecondary));
    painter->drawText(domainRect, Qt::AlignLeft | Qt::AlignVCenter, domainShown);
    if (!foundIn.isEmpty()) {
        const qreal x = parts.text.left() + domainMetrics.horizontalAdvance(domainShown);
        const QString text = (domainShown.isEmpty() ? QString() : Text::tr("  \u00B7  ")) + foundIn;
        painter->setPen(QColor(palette::kColorSky));
        painter->drawText(QRectF(x, domainRect.top(), parts.text.right() - x, domainRect.height()),
                          Qt::AlignLeft | Qt::AlignVCenter, domainMetrics.elidedText(text, Qt::ElideRight, static_cast<int>(parts.text.right() - x)));
    }

    // Category chip: icon + name in a full pill (left out on narrow rows; the detail still shows it).
    if (!parts.chip.isEmpty()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? QColor(palette::kColorDeepBlue) : glass::swatch("glass-raised"));
        painter->drawRoundedRect(parts.chip, kChipHeight / 2.0, kChipHeight / 2.0);
        const qreal iconLeft = parts.chipIconOnly ? parts.chip.center().x() - kChipIcon / 2.0 : parts.chip.left() + 12;
        const QRectF iconRect(iconLeft, parts.chip.center().y() - kChipIcon / 2.0, kChipIcon, kChipIcon);
        painter->drawPixmap(iconRect.toRect(), iconPixmap(chipIcon.isEmpty() ? "folder" : chipIcon,
                                                          QColor(palette::kTextPrimary), kChipIcon));
    }
    if (!parts.chip.isEmpty() && !parts.chipIconOnly) {
        const QRectF iconRect(parts.chip.left() + 12, parts.chip.center().y() - kChipIcon / 2.0, kChipIcon, kChipIcon);
        const QRectF textRect(iconRect.right() + 8, parts.chip.top(), parts.chip.right() - 14 - iconRect.right() - 8,
                              parts.chip.height());
        painter->setFont(chipFont);
        painter->setPen(QColor(palette::kTextPrimary));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(chipFont).elidedText(chipText, Qt::ElideRight, static_cast<int>(textRect.width())));
    }

    // Star and "⋯": a soft square behind whichever one the mouse is over.
    for (const QRectF& spot : {parts.star, parts.menu}) {
        if (hovered(option, spot)) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(palette::kBgElevated));
            painter->drawRoundedRect(spot, 8, 8);
        }
    }
    const qreal scale = (id == popId_) ? popScale_ : 1.0;
    const qreal starSide = kStarSide * scale;
    const QRectF starRect(parts.star.center().x() - starSide / 2, parts.star.center().y() - starSide / 2, starSide, starSide);
    paintStar(*painter, starRect, favorite, QColor(favorite ? palette::kFavorite : palette::kTextPrimary));
    // "⋯": three solid dots, white like the reference.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(palette::kTextPrimary));
    for (int dot = -1; dot <= 1; ++dot) {
        painter->drawEllipse(QPointF(parts.menu.center().x() + dot * 6.5, parts.menu.center().y()), 1.9, 1.9);
    }
    // Several chosen (X1): a small tick on each chosen row's monogram, so a multi-selection
    // reads differently from the one row whose details are open.
    if (selected && listView != nullptr && listView->selectionModel() != nullptr
        && listView->selectionModel()->selectedIndexes().size() >= 2) {
        const qreal side = 16;
        const QRectF badge(parts.monogram.right() - side + 4, parts.monogram.bottom() - side + 4, side, side);
        painter->setOpacity(1.0);
        painter->setPen(QPen(glass::swatch("glass-inner"), 2.0));
        painter->setBrush(QColor(palette::kColorPrimary));
        painter->drawEllipse(badge);
        painter->drawPixmap(badge.adjusted(3, 3, -3, -3).toRect(), iconPixmap("check", QColor(palette::kTextOnAccent), 10));
    }
    painter->restore();

    // The drop line while dragging: in the gap before this row (or after the last row).
    const int rows = index.model() != nullptr ? index.model()->rowCount() : 0;
    const bool lineAbove = dropGap_ == index.row();
    const bool lineBelow = dropGap_ == rows && index.row() == rows - 1;
    if (option.widget != nullptr && (lineAbove || lineBelow)) {
        const qreal y = lineAbove ? option.rect.top() + 1.5 : option.rect.bottom() - 1.0;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QPen line(QColor(palette::kColorPrimary), 2.5);
        line.setCapStyle(Qt::RoundCap);
        painter->setPen(line);
        painter->drawLine(QPointF(parts.card.left() + 10, y), QPointF(parts.card.right() - 10, y));
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(palette::kColorPrimary));
        painter->drawEllipse(QPointF(parts.card.left() + 6, y), 3.5, 3.5);
        painter->restore();
    }
}

QAbstractItemView* EntryRowDelegate::view() const {
    return qobject_cast<QAbstractItemView*>(parent());
}

bool EntryRowDelegate::isHotSpot(const QRect& rect, const QModelIndex& index, const QPoint& pos) const {
    const Parts parts = layoutFor(rect, index.data(EntryListModel::CategoryNameRole).toString(), uiFont(type::kNav));
    return parts.star.contains(pos) || parts.menu.contains(pos);
}

QPixmap EntryRowDelegate::rowPicture(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const qreal ratio = view() != nullptr ? view()->devicePixelRatioF() : 1.0;
    QPixmap picture(option.rect.size() * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    // A solid backing under the see-through card, so a row being dragged or slid doesn't let
    // the rows it passes over show through it.
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(palette::kBgSecondary));
    painter.drawRoundedRect(QRectF(QPointF(0, 0), QSizeF(option.rect.size())).adjusted(kInsetX + 0.75, kInsetY + 0.75,
                                                                                      -kInsetX - 0.75, -kInsetY - 0.75), 12, 12);
    QStyleOptionViewItem copy(option);
    copy.rect = QRect(QPoint(0, 0), option.rect.size());
    copy.widget = nullptr;  // no clipping, hover or slide state: just the card
    copy.state &= ~QStyle::State_MouseOver;
    paint(&painter, copy, index);
    return picture;
}

void EntryRowDelegate::setDraggedRow(qlonglong entryId) {
    draggedId_ = entryId;
}

void EntryRowDelegate::setDropGap(int gap) {
    dropGap_ = gap;
}

void EntryRowDelegate::startSlide(const QHash<qlonglong, qreal>& fromOffsets, qlonglong movedId,
                                  const QPixmap& picture, const QPoint& from, const QPoint& to) {
    QAbstractItemView* list = view();
    if (!motion::enabled() || list == nullptr) {
        return;
    }
    slide_->stop();
    slideFrom_ = fromOffsets;
    slideId_ = movedId;
    slideFromPos_ = from;
    slideToPos_ = to;
    if (slideCover_ == nullptr) {
        slideCover_ = new QLabel(list->viewport());
        slideCover_->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    slideCover_->setPixmap(picture);
    slideCover_->resize(picture.size() / picture.devicePixelRatio());
    slideCover_->move(from);
    slideCover_->show();
    slideCover_->raise();
    slideProgress_ = 0.0;
    slide_->start();
}

void EntryRowDelegate::showInserted(qlonglong entryId, const QList<qlonglong>& below) {
    if (!motion::enabled() || view() == nullptr) {
        return;
    }
    slide_->stop();
    slideFrom_.clear();
    for (qlonglong other : below) {
        slideFrom_.insert(other, -kRowHeight);  // each starts where it was: one row higher
    }
    slideId_ = 0;
    if (slideCover_ != nullptr) {
        slideCover_->hide();
    }
    slideProgress_ = 0.0;
    slide_->start();
    flashId_ = entryId;
    flash_->stop();
    flash_->start();
}

void EntryRowDelegate::showRemoved(const QPixmap& picture, const QPoint& at, const QList<qlonglong>& below) {
    QAbstractItemView* list = view();
    if (!motion::enabled() || list == nullptr) {
        return;
    }
    // The rows below start one row lower (where they were) and glide up.
    slide_->stop();
    slideFrom_.clear();
    for (qlonglong other : below) {
        slideFrom_.insert(other, kRowHeight);
    }
    slideId_ = 0;
    if (slideCover_ != nullptr) {
        slideCover_->hide();
    }
    slideProgress_ = 0.0;
    slide_->start();

    // The deleted row's picture fades out in its old place, under the rows sliding over it.
    if (picture.isNull()) {
        return;
    }
    if (vanishCover_ == nullptr) {
        vanishCover_ = new QLabel(list->viewport());
        vanishCover_->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto* effect = new QGraphicsOpacityEffect(vanishCover_);
        vanishCover_->setGraphicsEffect(effect);
        vanish_ = new QVariantAnimation(this);
        vanish_->setDuration(motion::kEmphasis);
        vanish_->setStartValue(1.0);
        vanish_->setEndValue(0.0);
        vanish_->setEasingCurve(motion::easing());
        connect(vanish_, &QVariantAnimation::valueChanged, this, [effect](const QVariant& value) {
            effect->setOpacity(value.toReal());
        });
        connect(vanish_, &QVariantAnimation::finished, vanishCover_, &QWidget::hide);
    }
    vanishCover_->setPixmap(picture);
    vanishCover_->resize(picture.size() / picture.devicePixelRatio());
    vanishCover_->move(at);
    vanishCover_->show();
    vanishCover_->lower();  // the sliding rows are painted by the list; the picture sits behind nothing else
    vanish_->stop();
    vanish_->start();
}

QSize EntryRowDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const {
    // No width of its own: the list stretches every row to its visible width. (Asking for the
    // old width made rows wider than the list after the scrollbar appeared, so it scrolled sideways.)
    return {0, index.data(EntryListModel::IsHeaderRole).toBool() ? kHeadingHeight : kRowHeight};
}

bool EntryRowDelegate::editorEvent(QEvent* event, QAbstractItemModel*, const QStyleOptionViewItem& option,
                                   const QModelIndex& index) {
    const auto type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::MouseButtonDblClick) {
        return false;
    }
    if (index.data(EntryListModel::IsHeaderRole).toBool()) {
        return true;  // headings have no buttons, and can't be chosen
    }
    const auto* mouse = static_cast<QMouseEvent*>(event);
    if (mouse->button() != Qt::LeftButton) {
        return false;
    }
    const Parts parts = layoutFor(option.rect, index.data(EntryListModel::CategoryNameRole).toString(),
                                  uiFont(type::kNav));
    const QPointF at = mouse->position();
    const bool onStar = parts.star.contains(at);
    const bool onMenu = parts.menu.contains(at);
    if (!onStar && !onMenu) {
        return false;  // the rest of the row selects it as usual
    }
    // Press and double-click on a hot spot are swallowed, so the row isn't selected by them.
    if (type == QEvent::MouseButtonRelease) {
        const qlonglong id = index.data(EntryListModel::IdRole).toLongLong();
        if (onStar) {
            popId_ = id;
            if (motion::enabled()) {
                pop_->stop();
                pop_->start();
            }
            emit favoriteToggled(id);
        } else {
            const auto* view = qobject_cast<const QAbstractItemView*>(option.widget);
            const QPoint below = parts.menu.bottomLeft().toPoint() + QPoint(0, 4);
            emit menuRequested(id, view != nullptr ? view->viewport()->mapToGlobal(below) : QCursor::pos());
        }
    }
    return true;
}

bool EntryRowDelegate::helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option,
                                 const QModelIndex& index) {
    if (event->type() == QEvent::ToolTip && index.isValid() && index.data(EntryListModel::IsHeaderRole).toBool()) {
        return true;  // no tooltip on a heading
    }
    if (event->type() == QEvent::ToolTip && index.isValid()) {
        const QString chip = index.data(EntryListModel::CategoryNameRole).toString();
        const Parts parts = layoutFor(option.rect, chip, uiFont(type::kNav));
        const QPointF at = event->pos();
        QString tip;
        if (parts.star.contains(at)) {
            tip = index.data(EntryListModel::FavoriteRole).toBool() ? Text::tr("Remove from favorites") : Text::tr("Add to favorites");
        } else if (parts.menu.contains(at)) {
            tip = Text::tr("More actions");
        } else if (!parts.chip.isEmpty() && parts.chip.contains(at)) {
            tip = Text::tr("Category: ") + chip;
        } else if (parts.text.contains(at)) {
            // A title cut with "…": the full one.
            const QString title = index.data(EntryListModel::TitleRole).toString();
            if (QFontMetrics(uiFont(type::kItem)).horizontalAdvance(title) > static_cast<int>(parts.text.width())) {
                tip = title;
            }
        }
        if (!tip.isEmpty()) {
            QToolTip::showText(event->globalPos(), tip, view);
            return true;
        }
        QToolTip::hideText();
        return true;  // no tooltip for the rest of the row
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

}  // namespace vault::ui
