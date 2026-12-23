#include "ui/dialogs/item_picker.h"
#include "ui/text.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kListHeight = 360;  // room for the rows the source offers (it gives at most 6)

}  // namespace

ItemPicker::ItemPicker(const QString& heading, const QString& message, Source source, QWidget* parent)
    : VaultDialog(parent), source_(std::move(source)) {
    setFixedWidth(520);

    auto* title = new QLabel(heading, this);
    title->setObjectName("dialogTitle");
    auto* text = new QLabel(message, this);
    text->setObjectName("subtitle");
    text->setWordWrap(true);

    search_ = new QLineEdit(this);
    search_->setObjectName("listSearch");
    search_->setStyleSheet("padding-left: 6px;");  // the icon below is a line-edit action, not painted
    search_->setPlaceholderText(Text::tr("Search credentials"));
    search_->setMinimumHeight(40);
    search_->addAction(icon("search", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
    search_->installEventFilter(this);
    connect(search_, &QLineEdit::textChanged, this, &ItemPicker::refresh);

    listArea_ = new QWidget(this);
    listArea_->setFixedHeight(kListHeight);
    list_ = new CommandPalette(this);  // floats over listArea_

    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    cancel->setAutoDefault(false);
    connect(cancel, &QPushButton::clicked, this, &ItemPicker::reject);
    auto* footer = new QHBoxLayout;
    footer->addStretch();
    footer->addWidget(cancel);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(12);
    layout->addWidget(title);
    layout->addWidget(text);
    layout->addSpacing(4);
    layout->addWidget(search_);
    layout->addWidget(listArea_);
    layout->addLayout(footer);
}

void ItemPicker::showEvent(QShowEvent* event) {
    VaultDialog::showEvent(event);
    search_->setFocus();
    QTimer::singleShot(0, this, &ItemPicker::refresh);  // once the layout has placed listArea_
}

void ItemPicker::refresh() {
    std::vector<PaletteEntry> lines;
    for (PickerItem& item : source_(search_->text())) {
        const std::int64_t id = item.id;
        item.line.run = [this, id] {
            chosen_ = id;
            accept();
        };
        lines.push_back(std::move(item.line));
    }
    list_->place(listArea_->mapTo(this, QPoint(0, 0)), listArea_->width());
    list_->showEntries(std::move(lines), Text::tr("No credentials match."));
}

bool ItemPicker::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            reject();
            return true;
        }
        if (list_->handleKey(key)) {
            return true;
        }
    }
    return VaultDialog::eventFilter(watched, event);
}

}  // namespace vault::ui
