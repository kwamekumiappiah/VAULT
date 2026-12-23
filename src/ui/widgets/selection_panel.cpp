#include "ui/widgets/selection_panel.h"
#include "ui/text.h"

#include <QColor>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/widgets/overlay_scroll_bar.h"

namespace vault::ui {

namespace {

QPushButton* actionButton(const QString& iconName, const QString& text, const char* objectName, QWidget* parent,
                          const QColor& iconColour) {
    auto* button = new QPushButton(icon(iconName, iconColour, 16), text, parent);
    if (objectName != nullptr) {
        button->setObjectName(objectName);
    }
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

}  // namespace

SelectionPanel::SelectionPanel(QWidget* parent) : QWidget(parent) {
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("detailScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    new OverlayScrollBar(scroll, this);
    auto* body = new QWidget;
    body->setObjectName("detailScrollBody");
    scroll->setWidget(body);

    auto* badge = new QLabel(body);
    badge->setPixmap(iconPixmap("circle-check", QColor(palette::kColorCyan), 40));
    badge->setAlignment(Qt::AlignCenter);
    heading_ = new QLabel(body);
    heading_->setObjectName("welcomeTitle");
    heading_->setAlignment(Qt::AlignCenter);
    auto* help = new QLabel(Text::tr("Ctrl+click adds or removes one, Shift+click selects a range, Ctrl+A selects all, "
                            "Esc clears."),
                            body);
    help->setObjectName("welcomeText");
    help->setAlignment(Qt::AlignCenter);
    help->setWordWrap(true);

    move_ = actionButton("folder", Text::tr("Move to category"), nullptr, body, QColor(palette::kTextSecondary));
    favorite_ = actionButton("star", Text::tr("Add to Favorites"), nullptr, body, QColor(palette::kFavorite));
    delete_ = actionButton("trash", QString(), "dangerButton", body, QColor(palette::kTextOnAccent));
    auto* clearButton = actionButton("x", Text::tr("Clear selection"), nullptr, body, QColor(palette::kTextSecondary));

    auto* listTitle = new QLabel(Text::tr("Selected"), body);
    listTitle->setObjectName("welcomeSectionTitle");
    rows_ = new QWidget(body);
    rowsLayout_ = new QVBoxLayout(rows_);
    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(2);

    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(28, 28, 28, 24);
    layout->setSpacing(10);
    layout->addWidget(badge);
    layout->addWidget(heading_);
    layout->addWidget(help);
    layout->addSpacing(10);
    layout->addWidget(move_);
    layout->addWidget(favorite_);
    layout->addWidget(delete_);
    layout->addWidget(clearButton);
    layout->addSpacing(14);
    layout->addWidget(listTitle);
    layout->addWidget(rows_);
    layout->addStretch(1);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    connect(move_, &QPushButton::clicked, this, [this] {
        QMenu menu(this);
        auto add = [&](const QString& iconName, const QString& name, std::optional<std::int64_t> id) {
            QAction* action = menu.addAction(icon(iconName, QColor(palette::kTextSecondary), 16), name);
            // Already where they all are: nothing to move.
            action->setEnabled(!(shared_.size() == 1 && shared_.front() == id));
            connect(action, &QAction::triggered, this, [this, id] { emit moveRequested(id); });
        };
        for (const core::Category& category : categories_) {
            add(QString::fromStdString(category.icon), QString::fromStdString(category.name), category.id);
        }
        menu.addSeparator();
        add("inbox", Text::tr("Uncategorized"), std::nullopt);
        menu.exec(move_->mapToGlobal(QPoint(0, move_->height() + 4)));
    });
    connect(favorite_, &QPushButton::clicked, this, [this] { emit favoriteRequested(!allFavorite_); });
    connect(delete_, &QPushButton::clicked, this, &SelectionPanel::deleteRequested);
    connect(clearButton, &QPushButton::clicked, this, &SelectionPanel::clearRequested);
}

void SelectionPanel::setSelection(const std::vector<const core::Entry*>& selected,
                                  const std::vector<core::Category>& categories) {
    categories_ = categories;
    const int count = static_cast<int>(selected.size());
    heading_->setText(QString(Text::tr("%1 credentials selected")).arg(count));
    delete_->setText(QString(Text::tr("Delete %1 credentials")).arg(count));

    allFavorite_ = !selected.empty();
    shared_.clear();
    for (const core::Entry* entry : selected) {
        allFavorite_ = allFavorite_ && entry->favorite;
        if (std::find(shared_.begin(), shared_.end(), entry->category_id) == shared_.end()) {
            shared_.push_back(entry->category_id);
        }
    }
    favorite_->setText(allFavorite_ ? Text::tr("Remove from Favorites") : Text::tr("Add to Favorites"));

    // The list of titles, each with its category.
    while (QLayoutItem* item = rowsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const core::Entry* entry : selected) {
        auto* row = new QWidget(rows_);
        row->setObjectName("welcomeRow");
        auto* title = new QLabel(row);
        title->setObjectName("welcomeRowTitle");
        auto* where = new QLabel(row);
        where->setObjectName("welcomeRowDetail");
        QString category = Text::tr("Uncategorized");
        for (const core::Category& c : categories_) {
            if (entry->category_id == c.id) {
                category = QString::fromStdString(c.name);
            }
        }
        where->setText(category);
        const QString full = QString::fromStdString(entry->title);
        title->setText(QFontMetrics(title->font()).elidedText(full, Qt::ElideRight, 260));
        title->setToolTip(full);
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(10, 6, 10, 6);
        line->setSpacing(10);
        line->addWidget(title, 1);
        line->addWidget(where);
        rowsLayout_->addWidget(row);
    }
}

void SelectionPanel::clear() {
    categories_.clear();
    shared_.clear();
    heading_->clear();
    while (QLayoutItem* item = rowsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

}  // namespace vault::ui
