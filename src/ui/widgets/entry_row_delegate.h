#pragma once

#include <QHash>
#include <QPixmap>
#include <QPoint>
#include <QStyledItemDelegate>

class QLabel;
class QVariantAnimation;

namespace vault::ui {

// Draws each entry in the list as a card, like docs/design/reference/vault-main.png:
//   [monogram]  Title                       [category chip]  ☆  ⋯
//               website
// The star and the "⋯" are hot spots: clicking them doesn't select the row but asks the
// screen to toggle the favourite, or to open the row's menu. A star that is clicked gives
// a short "pop".
// For rearranging (see VaultScreen) it also draws the drop line, fades the row being dragged,
// and plays the slide: rows glide from their old places to their new ones while the moved
// row passes over them (the rows it covers fade, so no slivers show through).
class EntryRowDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit EntryRowDelegate(QObject* parent = nullptr);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
                     const QModelIndex& index) override;
    bool helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option,
                   const QModelIndex& index) override;

    // True if `pos` (viewport coordinates) is on the star or "..." of the row in `rect`.
    bool isHotSpot(const QRect& rect, const QModelIndex& index, const QPoint& pos) const;

    // A picture of one row's card, as it is drawn now (for dragging and sliding).
    QPixmap rowPicture(const QStyleOptionViewItem& option, const QModelIndex& index) const;

    void setDraggedRow(qlonglong entryId);  // drawn faded while dragged; 0 = none
    void setDropGap(int gap);               // the line before row `gap` (= row count: after the last); -1 = none

    // The slide after a move: every row in `fromOffsets` starts that many px away from its
    // new place and glides into it; the moved row's picture travels from `from` to `to`
    // (viewport coordinates) on top of the others.
    void startSlide(const QHash<qlonglong, qreal>& fromOffsets, qlonglong movedId, const QPixmap& picture,
                    const QPoint& from, const QPoint& to);

    // A row just added: it fades in with a cyan glow while the rows in `below` slide down from
    // where they were (one row higher) to make room.
    void showInserted(qlonglong entryId, const QList<qlonglong>& below);

    // A row just deleted: its picture (taken before) fades out where it was, while the rows in
    // `below` slide up from where they were (one row lower) to close the gap.
    void showRemoved(const QPixmap& picture, const QPoint& at, const QList<qlonglong>& below);

signals:
    void favoriteToggled(qlonglong entryId);
    void menuRequested(qlonglong entryId, const QPoint& globalPos);  // where to open it

private:
    struct Parts {
        QRectF card, monogram, text, chip, star, menu;
        bool chipIconOnly = false;  // no room for the name: a round chip with just the icon
    };
    Parts layoutFor(const QRect& rect, const QString& chipText, const QFont& chipFont) const;

    QAbstractItemView* view() const;

    qlonglong draggedId_ = 0;
    int dropGap_ = -1;
    QVariantAnimation* slide_ = nullptr;
    QHash<qlonglong, qreal> slideFrom_;  // each row's starting offset from its new place
    qlonglong slideId_ = 0;               // the moved row (drawn by slideCover_ until it lands)
    qreal slideProgress_ = 1.0;           // 0..1, eased
    QLabel* slideCover_ = nullptr;        // the moved row's picture, travelling on top
    QPoint slideFromPos_, slideToPos_;

    QVariantAnimation* flash_ = nullptr;  // a new row fading in with a glow
    QVariantAnimation* vanish_ = nullptr;  // a deleted row's picture fading out
    QLabel* vanishCover_ = nullptr;
    qlonglong flashId_ = 0;
    qreal flashProgress_ = 1.0;           // 0..1; 1 = no flash

    QVariantAnimation* pop_ = nullptr;  // the star's pop
    qlonglong popId_ = 0;               // whose star is popping
    qreal popScale_ = 1.0;
};

}  // namespace vault::ui
