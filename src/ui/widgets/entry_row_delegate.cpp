#include "ui/widgets/entry_row_delegate.h"

#include <QAbstractItemView>
#include <QCursor>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QVariantAnimation>
#include <algorithm>

#include "ui/entry_list_model.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/theme.h"

namespace vault::ui {

namespace {

// Measured from docs/design/reference/vault-main.png (list card at 505 px wide).
constexpr int kRowHeight = 72;      // a 64 px card plus 8 px between cards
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
constexpr int kMinChipWidth = 72;   // less room than this: the chip is left out
constexpr qreal kPopScale = 1.35;   // the star grows to this when clicked, then settles

// `colour` mixed `amount` (0..1) of the way towards `towards`.
QColor mix(const QColor& colour, const QColor& towards, qreal amount) {
    return QColor::fromRgbF(colour.redF() + (towards.redF() - colour.redF()) * amount,
                            colour.greenF() + (towards.greenF() - colour.greenF()) * amount,
                            colour.blueF() + (towards.blueF() - colour.blueF()) * amount);
}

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

EntryRowDelegate::EntryRowDelegate(QObject* parent) : QStyledItemDelegate(parent), pop_(new QVariantAnimation(this)) {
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
        if (room >= kMinChipWidth) {
            parts.chip = QRectF(column, midY - kChipHeight / 2.0, std::min(wanted, room), kChipHeight);
            textRight = column - 12;
        }
    }
    parts.text = QRectF(textLeft, parts.card.top(), std::max<qreal>(0, textRight - textLeft), parts.card.height());
    return parts;
}

void EntryRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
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
    const auto* view = qobject_cast<const QAbstractItemView*>(option.widget);
    const bool cursor = !selected && view != nullptr && view->currentIndex() == index;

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

    // The card sits a step lighter than the list card. Hover and the keyboard cursor lift it
    // one more step (the cursor adds a dashed cyan outline). The chosen row is a see-through
    // blue with a bright blue outline that glows.
    const QColor base(palette::kBgSecondary);
    const QColor blue(palette::kColorPrimary);
    QColor fill = hover || cursor ? QColor(palette::kBgPanel) : base;
    QPen edge(QColor(palette::kBorderSubtle), 1.0);
    const QRectF card = parts.card.adjusted(0.75, 0.75, -0.75, -0.75);
    if (selected) {
        fill = mix(base, blue, 0.20);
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

    paintMonogram(*painter, parts.monogram, title);

    // Title over the website, each cut with "…" if it doesn't fit.
    const QFont titleFont = uiFont(type::kItem);
    const QFont domainFont = uiFont(type::kSecondary);
    const QFontMetrics titleMetrics(titleFont);
    const QFontMetrics domainMetrics(domainFont);
    const int width = static_cast<int>(parts.text.width());
    const qreal block = titleMetrics.height() + 2 + domainMetrics.height();
    const qreal top = parts.text.center().y() - block / 2;
    painter->setFont(titleFont);
    painter->setPen(QColor(palette::kTextPrimary));
    painter->drawText(QRectF(parts.text.left(), top, width, titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                      titleMetrics.elidedText(title, Qt::ElideRight, width));
    painter->setFont(domainFont);
    painter->setPen(QColor(palette::kTextSecondary));
    painter->drawText(QRectF(parts.text.left(), top + titleMetrics.height() + 2, width, domainMetrics.height()),
                      Qt::AlignLeft | Qt::AlignVCenter, domainMetrics.elidedText(domain, Qt::ElideRight, width));

    // Category chip: icon + name in a full pill (left out on narrow rows; the detail still shows it).
    if (!parts.chip.isEmpty()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? QColor(palette::kColorDeepBlue) : QColor(palette::kBgElevated));
        painter->drawRoundedRect(parts.chip, kChipHeight / 2.0, kChipHeight / 2.0);
        const QRectF iconRect(parts.chip.left() + 12, parts.chip.center().y() - kChipIcon / 2.0, kChipIcon, kChipIcon);
        painter->drawPixmap(iconRect.toRect(), iconPixmap(chipIcon.isEmpty() ? "folder" : chipIcon,
                                                          QColor(palette::kTextPrimary), kChipIcon));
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
    painter->restore();
}

QSize EntryRowDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const {
    // No width of its own: the list stretches every row to its visible width. (Asking for the
    // old width made rows wider than the list after the scrollbar appeared, so it scrolled sideways.)
    return {0, kRowHeight};
}

bool EntryRowDelegate::editorEvent(QEvent* event, QAbstractItemModel*, const QStyleOptionViewItem& option,
                                   const QModelIndex& index) {
    const auto type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::MouseButtonDblClick) {
        return false;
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
    if (event->type() == QEvent::ToolTip && index.isValid()) {
        const QString chip = index.data(EntryListModel::CategoryNameRole).toString();
        const Parts parts = layoutFor(option.rect, chip, uiFont(type::kNav));
        const QPointF at = event->pos();
        QString tip;
        if (parts.star.contains(at)) {
            tip = index.data(EntryListModel::FavoriteRole).toBool() ? "Remove from favorites" : "Add to favorites";
        } else if (parts.menu.contains(at)) {
            tip = "More actions";
        } else if (!parts.chip.isEmpty() && parts.chip.contains(at)) {
            tip = "Category: " + chip;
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
