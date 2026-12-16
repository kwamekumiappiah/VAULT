#include "ui/dialogs/category_dialog.h"

#include <QApplication>
#include <algorithm>
#include <QColor>
#include <QFrame>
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
#include <QVBoxLayout>
#include <utility>

#include "ui/dialogs/dialog_frame.h"
#include "ui/dialogs/icon_catalog.h"
#include "ui/icons.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kColumns = 10;
constexpr int kCell = 44;       // grid cell: a 36 px square plus spacing
constexpr int kItem = 36;       // the visible square of each icon
constexpr int kIconSize = 20;
constexpr int kVisibleRows = 4;  // a page taller than this scrolls (each page has 80)
constexpr int kIconRole = Qt::UserRole;
constexpr int kSearchRole = Qt::UserRole + 1;

// Each item fills its whole grid cell, and draws its 36 px square and icon in the
// middle of it, so the gaps are even on every side. (Qt's icon mode would otherwise
// place a smaller item at the left of the cell.)
class CenteredIconDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        const QIcon itemIcon = opt.icon;
        opt.icon = QIcon();
        opt.text.clear();
        opt.features &= ~QStyleOptionViewItem::HasDecoration;
        QRect square(0, 0, kItem, kItem);
        square.moveCenter(option.rect.center());
        opt.rect = square;
        // The square's background, hover and selection, as the stylesheet describes them.
        const QWidget* widget = option.widget;
        QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        QRect iconRect(0, 0, kIconSize, kIconSize);
        iconRect.moveCenter(square.center());
        itemIcon.paint(painter, iconRect);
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
class IconGrid : public QListWidget {
public:
    using QListWidget::QListWidget;

protected:
    void resizeEvent(QResizeEvent* event) override {
        QListWidget::resizeEvent(event);
        const int cell = viewport()->width() / kColumns;
        if (cell > 0 && gridSize().width() != cell) {
            setGridSize(QSize(cell, kCell));
        }
    }
};

// What the search box matches: the friendly name, the group, and Lucide's tags,
// so "money" finds the piggy bank and "travel" finds the whole Travel & places page.
QString searchText(const IconChoice& choice, const char* groupTitle) {
    return QString("%1 %2 %3").arg(choice.label, groupTitle, choice.keywords).toLower();
}

void addIconItem(QListWidget* list, const IconChoice& choice, const char* groupTitle) {
    auto* item = new QListWidgetItem(icon(choice.icon, QColor(palette::kTextSecondary), kIconSize), QString(), list);
    item->setToolTip(choice.label);
    item->setData(kIconRole, QString(choice.icon));
    item->setData(kSearchRole, searchText(choice, groupTitle));
}

}  // namespace

CategoryDialog::CategoryDialog(Mode mode, const QString& name, const QString& iconName,
                               Validator validator, QWidget* parent)
    : QDialog(parent), validator_(std::move(validator)), icon_(iconName.isEmpty() ? "folder" : iconName) {
    makeDialogFrame(this);
    const bool editing = mode == Mode::Edit;

    auto* heading = new QLabel(editing ? "Edit category" : "New category", this);
    heading->setObjectName("dialogTitle");

    // --- Preview card: what it is now (when editing) and what it will be ---
    auto* previewCard = new QFrame(this);
    previewCard->setObjectName("previewCard");
    auto* previewLayout = new QHBoxLayout(previewCard);
    previewLayout->setContentsMargins(14, 10, 14, 10);
    previewLayout->setSpacing(14);
    auto addPreviewColumn = [previewCard, previewLayout](const QString& caption, QLabel*& iconLabel,
                                                         QLabel*& nameLabel) {
        auto* column = new QVBoxLayout;
        auto* captionLabel = new QLabel(caption, previewCard);
        captionLabel->setObjectName("fieldName");
        iconLabel = new QLabel(previewCard);
        nameLabel = new QLabel(previewCard);
        nameLabel->setObjectName("previewName");
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        row->addWidget(iconLabel);
        row->addWidget(nameLabel, 1);
        column->addWidget(captionLabel);
        column->addLayout(row);
        previewLayout->addLayout(column, 1);
    };
    if (editing) {
        QLabel* currentIcon = nullptr;
        QLabel* currentName = nullptr;
        addPreviewColumn("Currently", currentIcon, currentName);
        currentIcon->setPixmap(iconPixmap(icon_, QColor(palette::kTextSecondary), 18));
        currentName->setText(name);
        auto* arrow = new QLabel(previewCard);
        arrow->setPixmap(iconPixmap("chevron-right", QColor(palette::kTextMuted), 18));
        previewLayout->addWidget(arrow);
    }
    addPreviewColumn(editing ? "After saving" : "Preview", previewIcon_, previewName_);

    // --- Name ---
    auto* nameLabel = new QLabel("Name", this);
    nameLabel->setObjectName("fieldName");
    nameEdit_ = new QLineEdit(name, this);
    nameEdit_->setPlaceholderText("e.g. Travel");
    nameEdit_->setMaxLength(64);  // the real limit (32) is explained by the message below
    problem_ = new QLabel(this);
    problem_->setObjectName("fieldError");

    // --- Icons: search, one page per group, page arrows ---
    auto* iconLabel = new QLabel("Icon", this);
    iconLabel->setObjectName("fieldName");
    auto* iconSearch = new QLineEdit(this);
    iconSearch->setPlaceholderText("Search icons, e.g. money, travel, music");
    iconSearch->setClearButtonEnabled(true);
    iconSearch->addAction(icon("search", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);

    pages_ = new QStackedWidget(this);
    pages_->setObjectName("iconPages");
    int startPage = -1;
    for (const IconGroupSpec& spec : iconGroups()) {
        QListWidget* list = makeIconList();
        for (const IconChoice& choice : spec.icons) {
            addIconItem(list, choice, spec.title);
            if (startPage < 0 && icon_ == choice.icon) {
                // Open on the current icon's page (its first one, if Shopping shares it).
                startPage = static_cast<int>(groupLists_.size());
            }
        }
        pages_->addWidget(list);
        groupLists_.push_back(list);
    }
    // Search results: one more page, shown only while searching.
    auto* resultsPage = new QWidget(pages_);
    auto* resultsLayout = new QVBoxLayout(resultsPage);
    resultsLayout->setContentsMargins(0, 0, 0, 0);
    noResults_ = new QLabel("No icons match. Try another word, or clear the search.", resultsPage);
    noResults_->setObjectName("hint");
    noResults_->setAlignment(Qt::AlignCenter);
    results_ = makeIconList();
    resultsLayout->addWidget(noResults_);
    resultsLayout->addWidget(results_);
    pages_->addWidget(resultsPage);
    pages_->setFixedHeight(kVisibleRows * kCell + 10);
    pages_->setMinimumWidth(kColumns * kCell + 26);  // sets the dialog width; IconGrid fills it exactly

    previousPage_ = new QToolButton(this);
    previousPage_->setObjectName("pageButton");
    previousPage_->setIcon(icon("chevron-left", QColor(palette::kTextPrimary), 18));
    previousPage_->setToolTip("Previous group");
    nextPage_ = new QToolButton(this);
    nextPage_->setObjectName("pageButton");
    nextPage_->setIcon(icon("chevron-right", QColor(palette::kTextPrimary), 18));
    nextPage_->setToolTip("Next group");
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

    // --- Buttons ---
    auto* cancelButton = new QPushButton("Cancel", this);
    saveButton_ = new QPushButton("Save", this);
    saveButton_->setObjectName("primaryButton");
    saveButton_->setDefault(true);  // Enter presses Save (when it's enabled)
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancelButton);
    buttons->addWidget(saveButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(6);
    layout->addWidget(heading);
    layout->addSpacing(8);
    layout->addWidget(previewCard);
    layout->addSpacing(8);
    layout->addWidget(nameLabel);
    layout->addWidget(nameEdit_);
    layout->addWidget(problem_);
    layout->addSpacing(8);
    layout->addWidget(iconLabel);
    layout->addWidget(iconSearch);
    layout->addWidget(pages_);
    layout->addLayout(pager);
    layout->addSpacing(12);
    layout->addLayout(buttons);

    connect(nameEdit_, &QLineEdit::textChanged, this, &CategoryDialog::updateState);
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
    connect(iconSearch, &QLineEdit::textChanged, this, &CategoryDialog::search);
    connect(previousPage_, &QToolButton::clicked, this, [this] { showPage(currentPage_ - 1); });
    connect(nextPage_, &QToolButton::clicked, this, [this] { showPage(currentPage_ + 1); });
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);  // Esc does the same
    connect(saveButton_, &QPushButton::clicked, this, &QDialog::accept);

    showPage(std::max(startPage, 0));
    chooseIcon(icon_);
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
    connect(list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current) {
        if (current != nullptr) {
            chooseIcon(current->data(kIconRole).toString());
        }
    });
    return list;
}

void CategoryDialog::chooseIcon(const QString& iconName) {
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
    }
    updateState();
}

void CategoryDialog::showPage(int index) {
    const int count = static_cast<int>(groupLists_.size());
    currentPage_ = std::max(0, std::min(index, count - 1));
    pages_->setCurrentIndex(currentPage_);
    pageTitle_->setText(QString("%1  ·  %2 of %3")
                            .arg(QString(iconGroups()[static_cast<std::size_t>(currentPage_)].title))
                            .arg(currentPage_ + 1)
                            .arg(count));
    previousPage_->setEnabled(currentPage_ > 0);
    nextPage_->setEnabled(currentPage_ < count - 1);
}

void CategoryDialog::search(const QString& text) {
    const QString needle = text.trimmed().toLower();
    if (needle.isEmpty()) {
        showPage(currentPage_);  // back to the page you were on
        return;
    }
    {
        const QSignalBlocker blocker(results_);
        results_->clear();
        QSet<QString> added;  // an icon can be on two pages (Shopping shares some); list it once
        for (const IconGroupSpec& spec : iconGroups()) {
            for (const IconChoice& choice : spec.icons) {
                if (searchText(choice, spec.title).contains(needle) && !added.contains(choice.icon)) {
                    added.insert(choice.icon);
                    addIconItem(results_, choice, spec.title);
                }
            }
        }
    }
    const int found = results_->count();
    noResults_->setVisible(found == 0);
    results_->setVisible(found > 0);
    pages_->setCurrentIndex(pages_->count() - 1);
    pageTitle_->setText(found == 1 ? QString("1 icon found") : QString("%1 icons found").arg(found));
    previousPage_->setEnabled(false);  // the arrows are for browsing groups, not results
    nextPage_->setEnabled(false);
    chooseIcon(icon_);  // keep the chosen icon highlighted if it's among the results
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
        // Say nothing while the field is simply empty; only complain about spaces-only.
        message = nameEdit_->text().isEmpty() ? QString() : QString("Enter a name.");
        break;
    case core::NameProblem::TooLong:
        message = QString("Use %1 characters or fewer.").arg(core::kMaxCategoryNameLength);
        break;
    case core::NameProblem::Duplicate:
        message = QString("A category called “%1” already exists.").arg(shown);
        break;
    case core::NameProblem::Reserved:
        message = QString("“%1” is used by VAULT itself. Choose another name.").arg(shown);
        break;
    }
    problem_->setText(message);
    problem_->setVisible(!message.isEmpty());
    saveButton_->setEnabled(problem == core::NameProblem::None);

    // Live preview of the category as it will look in the sidebar.
    previewIcon_->setPixmap(iconPixmap(icon_, QColor(palette::kColorPrimary), 18));
    previewName_->setText(shown.isEmpty() ? QString("(no name yet)") : shown);
}

}  // namespace vault::ui
