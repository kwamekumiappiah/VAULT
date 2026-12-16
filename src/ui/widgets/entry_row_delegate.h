#pragma once

#include <QPoint>
#include <QStyledItemDelegate>

class QVariantAnimation;

namespace vault::ui {

// Draws each entry in the list as a card, like docs/design/reference/vault-main.png:
//   [monogram]  Title                       [category chip]  ☆  ⋯
//               website
// The star and the "⋯" are hot spots: clicking them doesn't select the row but asks the
// screen to toggle the favourite, or to open the row's menu. A star that is clicked gives
// a short "pop".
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

signals:
    void favoriteToggled(qlonglong entryId);
    void menuRequested(qlonglong entryId, const QPoint& globalPos);  // where to open it

private:
    struct Parts {
        QRectF card, monogram, text, chip, star, menu;
    };
    Parts layoutFor(const QRect& rect, const QString& chipText, const QFont& chipFont) const;

    QVariantAnimation* pop_ = nullptr;  // the star's pop
    qlonglong popId_ = 0;               // whose star is popping
    qreal popScale_ = 1.0;
};

}  // namespace vault::ui
