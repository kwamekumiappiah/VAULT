#include "ui/dialogs/category_dialog.h"
#include "ui/text.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QColor>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QSet>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/dialogs/icon_catalog.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/widgets/row_layout.h"

namespace vault::ui {

namespace {

constexpr int kColumns = 10;
constexpr int kCell = 44;       // grid cell: a 36 px square plus spacing
constexpr int kItem = 36;       // the visible square of each icon
constexpr int kIconSize = 20;
constexpr int kVisibleRows = 5;  // a page taller than this scrolls (each page has 80)
constexpr int kIconRole = Qt::UserRole;
constexpr int kSearchRole = Qt::UserRole + 1;
constexpr qreal kPopScale = 1.12;  // the chosen icon briefly grows to this, then settles
constexpr int kRowHeight = 40;     // preview rows match the sidebar's rows
constexpr int kBadgeHeight = 24;
constexpr int kPreviewIconSize = 18;
constexpr int kChipColumns = 4;    // group chips: two rows of four

// Each item fills its whole grid cell, and draws its 36 px square and icon in the
// middle of it, so the gaps are even on every side. (Qt's icon mode would otherwise
// place a smaller item at the left of the cell.)
// - The chosen icon is drawn white on its bright square.
// - The icon named by the list's "popIcon" property is drawn scaled by "popScale": the
//   short "pop" when it has just been chosen.
class CenteredIconDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        const QString iconName = index.data(kIconRole).toString();
        const bool selected = (opt.state & QStyle::State_Selected) != 0;
        const QIcon itemIcon = opt.icon;
        opt.icon = QIcon();
        opt.text.clear();
        opt.features &= ~QStyleOptionViewItem::HasDecoration;

        const QWidget* widget = option.widget;
        qreal scale = 1.0;
        if (widget != nullptr && widget->property("popIcon").toString() == iconName) {
            scale = widget->property("popScale").toReal();
        }
        const int side = qRound(kItem * scale);
        QRect square(0, 0, side, side);
        square.moveCenter(option.rect.center());
        opt.rect = square;
        // The square's background, hover and selection, as the stylesheet describes them.
        QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        const int iconSide = qRound(kIconSize * scale);
        QRect iconRect(0, 0, iconSide, iconSide);
        iconRect.moveCenter(square.center());
        if (selected) {
            painter->drawPixmap(iconRect, iconPixmap(iconName, QColor(palette::kTextPrimary), iconSide));
        } else {
            itemIcon.paint(painter, iconRect);
        }
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override {
        if (const auto* view = qobject_cast<const QListView*>(option.widget); view != nullptr) {
            return view->gridSize();  // the whole cell
        }
        return {kItem, kItem};
    }
};

// An icon grid that always fits exactly kColumns per row: whenever its visible area
// changes size, each grid cell becomes one column's share of the width. (A fixed cell
// size has to guess the frame, padding and scrollbar widths, and left a gap.)
// The few pixels that don't divide by kColumns are split between the left and right
// edges, so the gaps on both sides of the grid match.
class IconGrid : public QListWidget {
public:
    using QListWidget::QListWidget;

protected:
    void resizeEvent(QResizeEvent* event) override {
        QListWidget::resizeEvent(event);
        // (Qt wraps the last column if the row fills the width exactly, so 1 px stays spare.)
        const QMargins margins = viewportMargins();
        const int total = viewport()->width() + margins.left() + margins.right();
        const int cell = (total - 1) / kColumns;
        if (cell <= 0) {
            return;
        }
        const int spare = total - 1 - cell * kColumns;
        const int left = spare / 2;
        const int right = spare - left;
        if (margins.left() != left || margins.right() != right) {
            setViewportMargins(left, 0, right, 0);  // resizes the viewport: same total
        }
        if (gridSize().width() != cell) {
            setGridSize(QSize(cell, kCell));
        }
    }
};

// What the search box matches: the friendly name, the group, and Lucide's tags,
// so "money" finds the piggy bank and "travel" finds the whole Travel & places page.
// An icon's name, e.g. "Folder", in the chosen language (icon_catalog marks them, context "Icon").
QString iconName(const IconChoice& choice) { return QCoreApplication::translate("Icon", choice.label); }

QString searchText(const IconChoice& choice, const QString& groupTitle) {
    // The name in the chosen language and in English, so both find it (L3).
    return QString("%1 %2 %3 %4").arg(iconName(choice), QString(choice.label), groupTitle, choice.keywords).toLower();
}

void addIconItem(QListWidget* list, const IconChoice& choice, const QString& groupTitle) {
    auto* item = new QListWidgetItem(icon(choice.icon, QColor(palette::kTextSecondary), kIconSize), QString(), list);
    item->setToolTip(iconName(choice));
    item->setData(kIconRole, QString(choice.icon));
    item->setData(kSearchRole, searchText(choice, groupTitle));
}

// A chip's label: long group names are cut before " & " ("Entertainment & media" becomes
// "Entertainment"); the full name is the chip's tooltip. On a button "&" marks a shortcut
// letter, so a real "&" is written "&&".
QString chipLabel(const QString& title) {
    const int amp = title.indexOf(" & ");
    const QString label = title.size() > 13 && amp > 0 ? title.left(amp) : title;
    return QString(label).replace("&", "&&");
}

// Draws the preview icon changing into another: the old icon grows a little and breaks
// into pieces that drift apart, turn and fade; then the new icon's pieces fly in from all
// sides in the accent blue and lock together, and the colour settles back to normal.
// It floats over the preview (bigger than the icon, so the pieces have room to travel) and
// ignores the mouse. setProgress(0..1) moves it along; the first part takes the old icon
// apart, the rest builds the new one. The pixmaps are drawn at twice the icon's size, so
// they stay sharp while enlarged.
class IconMorph : public QWidget {
public:
    explicit IconMorph(QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    // `iconSide` is the icon's normal size; the pixmaps are drawn larger than that.
    void start(const QPixmap& from, const QPixmap& to, const QPixmap& toAccent, int iconSide) {
        from_ = from;
        to_ = to;
        toAccent_ = toAccent;
        side_ = iconSide;
        progress_ = 0.0;
        raise();
        show();
        update();
    }

    void setProgress(qreal progress) {
        progress_ = progress;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        constexpr qreal kApart = 0.42;   // share of the time spent taking the old icon apart
        constexpr qreal kSettle = 0.82;  // after this, the new icon's colour settles back
        // The icon swells to 130% around the change and shrinks back as the new one locks.
        const qreal zoom = 1.0 + 0.3 * std::sin(progress_ * kPi);
        if (progress_ < kApart) {
            const qreal t = progress_ / kApart;
            drawPieces(painter, from_, t * t, zoom);  // speeds up as it breaks
            return;
        }
        const qreal t = (progress_ - kApart) / (kSettle - kApart);
        if (t < 1.0) {
            const qreal settle = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);  // ease out: slows as it locks
            drawPieces(painter, toAccent_, 1.0 - settle, zoom);
            return;
        }
        // Locked together: fade from the accent blue to the normal colour.
        const qreal c = (progress_ - kSettle) / (1.0 - kSettle);
        painter.setOpacity(1.0 - c);
        drawPieces(painter, toAccent_, 0.0, zoom);
        painter.setOpacity(c);
        drawPieces(painter, to_, 0.0, zoom);
    }

private:
    // spread 0: the whole icon in place; 1: pieces fully scattered and invisible.
    // zoom: how much bigger than normal the icon is drawn.
    void drawPieces(QPainter& painter, const QPixmap& pixmap, qreal spread, qreal zoom) {
        const qreal ratio = static_cast<qreal>(pixmap.width()) / (side_ * zoom);  // source px per drawn px
        const QSizeF size(side_ * zoom, side_ * zoom);
        const QPointF centre = QRectF(rect()).center();
        const QPointF origin = centre - QPointF(size.width() / 2, size.height() / 2);
        if (spread <= 0.0) {
            painter.drawPixmap(QRectF(origin, size), pixmap, QRectF(pixmap.rect()));
            return;
        }
        const qreal opacity = painter.opacity();
        constexpr int kPieces = 3;      // a 3 x 3 grid of pieces: big enough to see
        constexpr qreal kTravel = 12.0;  // px the outer pieces drift
        const qreal tw = size.width() / kPieces;
        const qreal th = size.height() / kPieces;
        for (int i = 0; i < kPieces; ++i) {
            for (int j = 0; j < kPieces; ++j) {
                const int k = i * kPieces + j;
                const QPointF piece = origin + QPointF((i + 0.5) * tw, (j + 0.5) * th);
                QPointF away = piece - centre;
                const qreal length = std::max(0.5, std::hypot(away.x(), away.y()));
                away /= length;
                // Each piece gets its own (fixed, not random) distance and turn, so the
                // break-up looks natural but is the same every time.
                const qreal distance = kTravel * (0.6 + 0.4 * ((k * 53) % 10) / 10.0);
                const qreal turn = static_cast<qreal>((k * 37) % 40 - 20);  // -20..19 degrees
                painter.save();
                painter.setOpacity(opacity * (1.0 - spread));
                painter.translate(piece + away * distance * spread);
                painter.rotate(turn * spread);
                painter.scale(1.0 - 0.4 * spread, 1.0 - 0.4 * spread);
                painter.drawPixmap(QRectF(-tw / 2, -th / 2, tw, th), pixmap,
                                   QRectF(i * tw * ratio, j * th * ratio, tw * ratio, th * ratio));
                painter.restore();
            }
        }
    }

    static constexpr qreal kPi = 3.14159265358979;
    QPixmap from_;
    QPixmap to_;
    QPixmap toAccent_;
    int side_ = 18;
    qreal progress_ = 0.0;
};

// A row drawn exactly like a sidebar category row: icon, name and count badge.
struct PreviewRow {
    QLabel* icon = nullptr;
    QLabel* name = nullptr;
};

PreviewRow addPreviewRow(QWidget* card, QVBoxLayout* cardLayout, const QString& caption, std::size_t count) {
    auto* line = new QHBoxLayout;
    line->setSpacing(10);
    auto* captionLabel = new QLabel(caption, card);
    captionLabel->setObjectName("fieldName");
    captionLabel->setFixedWidth(86);
    // A button only so buildRow() lays it out exactly like the sidebar's rows; it can't
    // be clicked or focused.
    auto* row = new QPushButton(card);
    row->setObjectName("previewRow");
    row->setFixedHeight(kRowHeight);
    row->setFocusPolicy(Qt::NoFocus);
    row->setAttribute(Qt::WA_TransparentForMouseEvents);
    const RowParts parts = buildRow(row, QString(), 12);
    parts.text->setObjectName("navText");
    parts.text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    parts.layout->setStretchFactor(parts.text, 1);
    auto* badge = new QLabel(QString::number(count), row);
    badge->setObjectName("countBadge");
    badge->setAlignment(Qt::AlignCenter);
    badge->setFixedHeight(kBadgeHeight);
    parts.layout->addWidget(badge, 0, Qt::AlignVCenter);
    line->addWidget(captionLabel);
    line->addWidget(row, 1);
    cardLayout->addLayout(line);
    return {parts.icon, parts.text};
}

}  // namespace

CategoryDialog::CategoryDialog(Mode mode, const QString& name, const QString& iconName, std::size_t count,
                               Validator validator, QWidget* parent)
    : VaultDialog(parent), validator_(std::move(validator)), icon_(iconName.isEmpty() ? "folder" : iconName) {
    const bool editing = mode == Mode::Edit;

    // --- Heading and the close button ---
    auto* heading = new QLabel(editing ? Text::tr("Edit category") : Text::tr("New category"), this);
    heading->setObjectName("dialogTitle");
    auto* closeButton = new QToolButton(this);
    closeButton->setObjectName("dialogClose");
    closeButton->setIcon(icon("x", QColor(palette::kTextSecondary), 16));
    closeButton->setIconSize(QSize(16, 16));
    closeButton->setFixedSize(30, 28);
    closeButton->setToolTip(Text::tr("Close (Esc)"));
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setFocusPolicy(Qt::NoFocus);  // Esc does the same from the keyboard
    auto* top = new QHBoxLayout;
    top->addWidget(heading, 1);
    top->addWidget(closeButton, 0, Qt::AlignTop);

    // --- Preview: the category as a sidebar row (what it is now, when editing) ---
    auto* previewCard = new QFrame(this);
    previewCard->setObjectName("previewCard");
    auto* previewLayout = new QVBoxLayout(previewCard);
    previewLayout->setContentsMargins(14, 6, 10, 6);
    previewLayout->setSpacing(2);
    if (editing) {
        const PreviewRow current = addPreviewRow(previewCard, previewLayout, Text::tr("Currently"), count);
        current.icon->setPixmap(iconPixmap(icon_, QColor(palette::kTextSecondary), kPreviewIconSize));
        current.name->setText(name);
    }
    const PreviewRow after = addPreviewRow(previewCard, previewLayout, editing ? Text::tr("After saving") : Text::tr("Preview"), count);
    previewIcon_ = after.icon;
    previewName_ = after.name;

    // --- Name ---
    auto* nameLabel = new QLabel(Text::tr("Name"), this);
    nameLabel->setObjectName("fieldName");
    nameEdit_ = new QLineEdit(name, this);
    nameEdit_->setPlaceholderText(Text::tr("e.g. Travel"));
    nameEdit_->setMaxLength(64);  // the real limit (32) is explained by the message below
    problem_ = new QLabel(this);
    problem_->setObjectName("fieldError");
    // Its line is always reserved, so a message appearing or going never pushes the rest of
    // the dialog up or down.
    QSizePolicy keepSpace = problem_->sizePolicy();
    keepSpace.setRetainSizeWhenHidden(true);
    problem_->setSizePolicy(keepSpace);
    problem_->hide();
    // The message fades in: an opacity effect is put on it for the fade only, and removed
    // when the fade ends (a leftover effect can stop the label from being drawn).
    problemAnimation_ = new QVariantAnimation(this);
    problemAnimation_->setDuration(motion::kFast);
    problemAnimation_->setEasingCurve(motion::easing());
    problemAnimation_->setStartValue(0.0);
    problemAnimation_->setEndValue(1.0);
    connect(problemAnimation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        if (problemFade_ != nullptr) {
            problemFade_->setOpacity(value.toReal());
        }
    });
    connect(problemAnimation_, &QVariantAnimation::finished, this, [this] {
        problem_->setGraphicsEffect(nullptr);  // deletes the effect
        problemFade_ = nullptr;
    });

    // --- Icons: search, group chips, one page per group, page arrows ---
    auto* iconLabel = new QLabel(Text::tr("Icon"), this);
    iconLabel->setObjectName("fieldName");
    auto* iconSearch = new QLineEdit(this);
    iconSearch->setPlaceholderText(Text::tr("Search icons, e.g. money, travel, music"));
    iconSearch->setClearButtonEnabled(true);
    iconSearch->addAction(icon("search", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);

    chips_ = new QButtonGroup(this);
    chips_->setExclusive(true);
    auto* chipGrid = new QGridLayout;
    chipGrid->setContentsMargins(0, 2, 0, 2);
    chipGrid->setHorizontalSpacing(6);
    chipGrid->setVerticalSpacing(6);

    pages_ = new QStackedWidget(this);
    pages_->setObjectName("iconPages");
    int startPage = -1;
    for (const IconGroupSpec& spec : iconGroups()) {
        const int index = static_cast<int>(groupLists_.size());
        QListWidget* list = makeIconList();
        for (const IconChoice& choice : spec.icons) {
            addIconItem(list, choice, Text::tr(spec.title));
            if (startPage < 0 && icon_ == choice.icon) {
                // Open on the current icon's page (its first one, if Shopping shares it).
                startPage = index;
            }
        }
        pages_->addWidget(list);
        groupLists_.push_back(list);

        auto* chip = new QPushButton(chipLabel(Text::tr(spec.title)), this);
        chip->setObjectName("groupChip");
        chip->setCheckable(true);
        chip->setToolTip(Text::tr(spec.title));
        chip->setCursor(Qt::PointingHandCursor);
        chip->setFocusPolicy(Qt::TabFocus);
        chip->setAutoDefault(false);  // Enter in the name field never "clicks" a chip
        chips_->addButton(chip, index);
        chipGrid->addWidget(chip, index / kChipColumns, index % kChipColumns);
    }
    // Search results: one more page, shown only while searching.
    auto* resultsPage = new QWidget(pages_);
    auto* resultsLayout = new QVBoxLayout(resultsPage);
    resultsLayout->setContentsMargins(0, 0, 0, 0);
    noResults_ = new QLabel(Text::tr("No icons match. Try another word, or clear the search."), resultsPage);
    noResults_->setObjectName("hint");
    noResults_->setAlignment(Qt::AlignCenter);
    results_ = makeIconList();
    resultsLayout->addWidget(noResults_);
    resultsLayout->addWidget(results_);
    pages_->addWidget(resultsPage);
    pages_->setFixedHeight(kVisibleRows * kCell + 10);
    pages_->setMinimumWidth(kColumns * kCell + 26);  // sets the dialog width; IconGrid fills it exactly

    // While pages slide, this box covers them, showing the old and new page side by side.
    slideBox_ = new QWidget(this);
    slideBox_->hide();
    slideStrip_ = new QLabel(slideBox_);
    slide_ = new QVariantAnimation(this);
    slide_->setDuration(motion::kNormal);
    slide_->setEasingCurve(motion::easing());
    connect(slide_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& x) { slideStrip_->move(x.toInt(), 0); });
    connect(slide_, &QVariantAnimation::finished, slideBox_, &QWidget::hide);

    previousPage_ = new QToolButton(this);
    previousPage_->setObjectName("pageButton");
    previousPage_->setIcon(icon("chevron-left", QColor(palette::kTextPrimary), 18));
    previousPage_->setToolTip(Text::tr("Previous group"));
    nextPage_ = new QToolButton(this);
    nextPage_->setObjectName("pageButton");
    nextPage_->setIcon(icon("chevron-right", QColor(palette::kTextPrimary), 18));
    nextPage_->setToolTip(Text::tr("Next group"));
    for (QToolButton* button : {previousPage_, nextPage_}) {
        button->setIconSize(QSize(18, 18));
        button->setFixedSize(34, 30);
        button->setCursor(Qt::PointingHandCursor);
    }
    pageTitle_ = new QLabel(this);
    pageTitle_->setObjectName("pageTitleLabel");
    pageTitle_->setAlignment(Qt::AlignCenter);
    auto* pager = new QHBoxLayout;
    pager->addWidget(previousPage_);
    pager->addWidget(pageTitle_, 1);
    pager->addWidget(nextPage_);

    // The chosen icon's "pop": grows a little, then settles back.
    pop_ = new QVariantAnimation(this);
    pop_->setDuration(motion::kEmphasis);
    pop_->setStartValue(1.0);
    pop_->setKeyValueAt(0.4, kPopScale);
    pop_->setEndValue(1.0);
    connect(pop_, &QVariantAnimation::valueChanged, this, [this](const QVariant& scale) {
        std::vector<QListWidget*> lists = groupLists_;
        lists.push_back(results_);
        for (QListWidget* list : lists) {
            list->setProperty("popScale", scale);
            list->viewport()->update();
        }
    });

    // The preview icon takes itself apart and builds the new one (IconMorph).
    morph_ = new IconMorph(this);
    previewMorph_ = new QVariantAnimation(this);
    previewMorph_->setDuration(motion::kShowpiece);
    previewMorph_->setStartValue(0.0);
    previewMorph_->setEndValue(1.0);  // linear: IconMorph eases each half itself
    connect(previewMorph_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& value) { static_cast<IconMorph*>(morph_)->setProgress(value.toReal()); });
    connect(previewMorph_, &QVariantAnimation::finished, this, [this] {
        morph_->hide();
        previewIcon_->setPixmap(iconPixmap(previewIconName_, QColor(palette::kTextSecondary), kPreviewIconSize));
    });

    // The name field shakes when Enter is pressed on a name that can't be saved.
    shake_ = new QVariantAnimation(this);
    shake_->setDuration(motion::kEmphasis);
    shake_->setStartValue(0);
    shake_->setKeyValueAt(0.15, 6);
    shake_->setKeyValueAt(0.35, -6);
    shake_->setKeyValueAt(0.55, 4);
    shake_->setKeyValueAt(0.75, -3);
    shake_->setEndValue(0);
    connect(shake_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& offset) { nameEdit_->move(shakeBaseX_ + offset.toInt(), nameEdit_->y()); });

    // --- Buttons ---
    auto* cancelButton = new QPushButton(Text::tr("Cancel"), this);
    cancelButton->setAutoDefault(false);  // Enter never cancels
    saveButton_ = new QPushButton(Text::tr("Save"), this);
    saveButton_->setObjectName("primaryButton");
    saveButton_->setDefault(true);  // Enter presses Save (when it's enabled)
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancelButton);
    buttons->addWidget(saveButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 16, 20);
    layout->setSpacing(6);
    layout->addLayout(top);
    layout->addSpacing(4);
    // Everything below the heading keeps the dialog's 24 px right margin; only ✕ sits closer
    // to the corner.
    auto* body = new QVBoxLayout;
    body->setContentsMargins(0, 0, 8, 0);
    body->setSpacing(6);
    body->addWidget(previewCard);
    body->addSpacing(8);
    body->addWidget(nameLabel);
    body->addWidget(nameEdit_);
    body->addWidget(problem_);
    body->addSpacing(8);
    body->addWidget(iconLabel);
    body->addWidget(iconSearch);
    body->addLayout(chipGrid);
    body->addWidget(pages_);
    body->addLayout(pager);
    body->addSpacing(12);
    body->addLayout(buttons);
    layout->addLayout(body);

    connect(nameEdit_, &QLineEdit::textChanged, this, [this] {
        insistOnName_ = false;  // a new attempt: only complain about spaces-only again
        updateState();
    });
    // Capitalise the first letter as you type, so what you see is what gets saved.
    // (textEdited fires only for typing, not for setText(), so this can't loop.)
    connect(nameEdit_, &QLineEdit::textEdited, this, [this](const QString& text) {
        int first = 0;
        while (first < text.size() && text[first].isSpace()) {
            ++first;
        }
        if (first < text.size() && text[first].isLower()) {
            const int cursor = nameEdit_->cursorPosition();
            QString fixed = text;
            fixed[first] = fixed[first].toUpper();
            nameEdit_->setText(fixed);
            nameEdit_->setCursorPosition(cursor);
        }
    });
    connect(nameEdit_, &QLineEdit::returnPressed, this, [this] {
        if (!saveButton_->isEnabled()) {
            rejectName();  // (a valid name: Enter presses Save, the default button)
        }
    });
    connect(iconSearch, &QLineEdit::textChanged, this, &CategoryDialog::search);
    connect(chips_, &QButtonGroup::idClicked, this, [this](int index) { showPage(index, true); });
    connect(previousPage_, &QToolButton::clicked, this, [this] { showPage(currentPage_ - 1, true); });
    connect(nextPage_, &QToolButton::clicked, this, [this] { showPage(currentPage_ + 1, true); });
    connect(closeButton, &QToolButton::clicked, this, &QDialog::reject);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);  // Esc does the same
    connect(saveButton_, &QPushButton::clicked, this, &QDialog::accept);

    showPage(std::max(startPage, 0), false);
    setPreviewIcon(icon_, false);
    chooseIcon(icon_, false);
    nameEdit_->selectAll();
    nameEdit_->setFocus();
}

QString CategoryDialog::name() const {
    return nameEdit_->text();
}

QListWidget* CategoryDialog::makeIconList() {
    auto* list = new IconGrid;
    list->setObjectName("iconList");
    list->setViewMode(QListView::IconMode);  // a wrapping grid instead of rows
    list->setMovement(QListView::Static);    // icons can't be dragged around
    list->setResizeMode(QListView::Adjust);
    list->setFlow(QListView::LeftToRight);
    list->setWrapping(true);
    list->setGridSize(QSize(kCell, kCell));
    list->setUniformItemSizes(true);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);  // fixed width, so the columns never jump
    list->setItemDelegate(new CenteredIconDelegate(list));
    // Only a real choice (a click, or the arrow keys) picks an icon. Qt also moves a list's
    // "current" item by itself, e.g. to the first icon when a new page takes the keyboard
    // focus; that must not replace the icon already chosen on another page.
    connect(list, &QListWidget::itemSelectionChanged, this, [this, list] {
        const QList<QListWidgetItem*> selected = list->selectedItems();
        if (!selected.isEmpty()) {
            chooseIcon(selected.first()->data(kIconRole).toString(), true);
        }
    });
    return list;
}

void CategoryDialog::chooseIcon(const QString& iconName, bool animate) {
    const bool changed = iconName != icon_;
    icon_ = iconName;
    // Highlight it on every page (group pages and search results), and nothing else.
    std::vector<QListWidget*> lists = groupLists_;
    lists.push_back(results_);
    for (QListWidget* list : lists) {
        const QSignalBlocker blocker(list);
        QListWidgetItem* match = nullptr;
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->data(kIconRole).toString() == iconName) {
                match = list->item(row);
            }
        }
        list->setCurrentItem(match);
        if (match == nullptr) {
            list->clearSelection();
        } else {
            list->scrollToItem(match);
        }
        list->setProperty("popIcon", iconName);
        list->setProperty("popScale", 1.0);
    }
    if (animate && changed && motion::enabled()) {
        pop_->stop();
        pop_->start();
    }
    setPreviewIcon(iconName, animate && changed);
    updateState();
}

void CategoryDialog::setPreviewIcon(const QString& iconName, bool animate) {
    const QPixmap to = iconPixmap(iconName, QColor(palette::kTextSecondary), kPreviewIconSize);
    if (!animate || !motion::enabled() || previewIconName_.isEmpty() || !isVisible()) {
        previewMorph_->stop();
        morph_->hide();
        previewIconName_ = iconName;
        previewIcon_->setPixmap(to);
        return;
    }
    // From the icon it was heading to (if it's still changing), to the new one; drawn at
    // twice the size so they stay sharp while the morph enlarges them.
    const int big = kPreviewIconSize * 2;
    const QPixmap from = iconPixmap(previewIconName_, QColor(palette::kTextSecondary), big);
    const QPixmap bigTo = iconPixmap(iconName, QColor(palette::kTextSecondary), big);
    const QPixmap bigAccent = iconPixmap(iconName, QColor(palette::kColorPrimary), big);
    previewIconName_ = iconName;
    previewMorph_->stop();
    // While it animates, the row keeps the icon's space but shows nothing there; the morph
    // floats over that spot, with room around it for the pieces to travel.
    QPixmap blank(to.size());
    blank.setDevicePixelRatio(to.devicePixelRatio());
    blank.fill(Qt::transparent);
    previewIcon_->setPixmap(blank);
    const QPoint centre = previewIcon_->mapTo(this, previewIcon_->rect().center());
    constexpr int kSide = 72;  // room for the pieces to fly
    morph_->setGeometry(centre.x() - kSide / 2, centre.y() - kSide / 2, kSide, kSide);
    static_cast<IconMorph*>(morph_)->start(from, bigTo, bigAccent, kPreviewIconSize);
    previewMorph_->start();
}

void CategoryDialog::showPage(int index, bool animate) {
    const int count = static_cast<int>(groupLists_.size());
    const int target = std::max(0, std::min(index, count - 1));
    const int shown = pages_->currentIndex();
    currentPage_ = target;
    if (animate && shown != target && shown < count && motion::enabled() && isVisible()) {
        slidePages(shown, target);
    } else {
        pages_->setCurrentIndex(target);
    }
    pageTitle_->setText(QString(Text::tr("%1  ·  %2 of %3"))
                            .arg(Text::tr(iconGroups()[static_cast<std::size_t>(target)].title))
                            .arg(target + 1)
                            .arg(count));
    previousPage_->setEnabled(target > 0);
    nextPage_->setEnabled(target < count - 1);
    chips_->button(target)->setChecked(true);
}

void CategoryDialog::slidePages(int fromIndex, int toIndex) {
    // Take a picture of the page that shows now and of the one coming, put them side by
    // side on a strip, and slide the strip across a box that covers the pages. The real
    // grids switch at once underneath, so they never jump.
    slide_->stop();
    // A picture of the pages on the dialog's own background. (grab() would put Qt's default
    // window colour, which is light, behind the grid's rounded corners.)
    auto picture = [this] {
        const qreal ratio = devicePixelRatioF();
        QPixmap pixmap(pages_->size() * ratio);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(QColor(palette::kBgPanel));
        pages_->render(&pixmap, QPoint(), QRegion(), QWidget::DrawChildren);
        return pixmap;
    };
    const QPixmap from = picture();
    pages_->setCurrentIndex(toIndex);
    QWidget* next = pages_->currentWidget();
    next->setGeometry(pages_->rect());
    if (auto* list = qobject_cast<QListWidget*>(next); list != nullptr) {
        list->doItemsLayout();  // a page never shown before has no item positions yet
    }
    const QPixmap to = picture();

    const QSize size = pages_->size();
    const bool forward = toIndex > fromIndex;  // forward: the new page comes in from the right
    QPixmap strip(QSize(size.width() * 2, size.height()) * from.devicePixelRatio());
    strip.setDevicePixelRatio(from.devicePixelRatio());
    // The dialog's own background: the pictures' rounded corners are see-through.
    strip.fill(QColor(palette::kBgPanel));
    {
        QPainter painter(&strip);
        painter.drawPixmap(0, 0, forward ? from : to);
        painter.drawPixmap(size.width(), 0, forward ? to : from);
    }
    slideStrip_->setPixmap(strip);
    slideStrip_->resize(size.width() * 2, size.height());
    slideBox_->setGeometry(pages_->geometry());
    slideBox_->raise();
    slideBox_->show();
    slide_->setStartValue(forward ? 0 : -size.width());
    slide_->setEndValue(forward ? -size.width() : 0);
    slideStrip_->move(slide_->startValue().toInt(), 0);
    slide_->start();
}

void CategoryDialog::search(const QString& text) {
    const QString needle = text.trimmed().toLower();
    searching_ = !needle.isEmpty();
    for (QAbstractButton* chip : chips_->buttons()) {
        chip->setEnabled(!searching_);  // the chips are for browsing groups, not results
    }
    if (!searching_) {
        showPage(currentPage_, false);  // back to the page you were on
        return;
    }
    slide_->stop();
    slideBox_->hide();
    {
        const QSignalBlocker blocker(results_);
        results_->clear();
        QSet<QString> added;  // an icon can be on two pages (Shopping shares some); list it once
        for (const IconGroupSpec& spec : iconGroups()) {
            for (const IconChoice& choice : spec.icons) {
                if (searchText(choice, Text::tr(spec.title)).contains(needle) && !added.contains(choice.icon)) {
                    added.insert(choice.icon);
                    addIconItem(results_, choice, Text::tr(spec.title));
                }
            }
        }
    }
    const int found = results_->count();
    noResults_->setVisible(found == 0);
    results_->setVisible(found > 0);
    pages_->setCurrentIndex(pages_->count() - 1);
    pageTitle_->setText(Text::tr("%n icon(s) found", nullptr, static_cast<int>(found)));
    previousPage_->setEnabled(false);  // the arrows are for browsing groups, not results
    nextPage_->setEnabled(false);
    chooseIcon(icon_, false);  // keep the chosen icon highlighted if it's among the results
}

void CategoryDialog::updateState() {
    const std::string typed = nameEdit_->text().toStdString();
    const QString shown = QString::fromStdString(core::clean_category_name(typed));
    const core::NameProblem problem = validator_(typed);

    QString message;
    switch (problem) {
    case core::NameProblem::None:
        break;
    case core::NameProblem::Empty:
        // Say nothing while the field is simply empty (unless Enter was pressed on it);
        // complain about spaces-only straight away.
        message = nameEdit_->text().isEmpty() && !insistOnName_ ? QString() : QString(Text::tr("Enter a name."));
        break;
    case core::NameProblem::TooLong:
        message = QString(Text::tr("Use %1 characters or fewer.")).arg(core::kMaxCategoryNameLength);
        break;
    case core::NameProblem::NoLetters:
        message = QString(Text::tr("Use at least one letter or number."));
        break;
    case core::NameProblem::Duplicate:
        message = QString(Text::tr("A category called “%1” already exists.")).arg(shown);
        break;
    case core::NameProblem::Reserved:
        message = QString(Text::tr("“%1” is used by VAULT itself. Choose another name.")).arg(shown);
        break;
    }
    const bool appearing = !message.isEmpty() && problem_->isHidden();
    problem_->setText(message);
    problem_->setVisible(!message.isEmpty());
    if (appearing && motion::enabled()) {
        problemAnimation_->stop();
        problemFade_ = new QGraphicsOpacityEffect(problem_);
        problemFade_->setOpacity(0.0);
        problem_->setGraphicsEffect(problemFade_);  // replaces (and deletes) any earlier one
        problemAnimation_->start();
    }
    saveButton_->setEnabled(problem == core::NameProblem::None);

    // Live preview of the category as it will look in the sidebar.
    previewName_->setText(shown.isEmpty() ? QString(Text::tr("(no name yet)")) : shown);
}

void CategoryDialog::rejectName() {
    insistOnName_ = true;
    updateState();
    if (!motion::enabled()) {
        return;
    }
    if (shake_->state() == QAbstractAnimation::Running) {
        shake_->stop();
    } else {
        layout()->activate();  // the message may have just appeared: settle the layout first
        shakeBaseX_ = nameEdit_->x();
    }
    shake_->start();
}

}  // namespace vault::ui
