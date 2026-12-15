#include "ui/widgets/entry_detail.h"

#include <QFormLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace vault::ui {

namespace {

QLabel* makeFieldName(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName("fieldName");
    return label;
}

QLabel* makeFieldValue(QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    return label;
}

}  // namespace

EntryDetail::EntryDetail(QWidget* parent) : QWidget(parent) {
    stack_ = new QStackedWidget(this);

    emptyLabel_ = new QLabel("Select an item to see its details.", stack_);
    emptyLabel_->setObjectName("hint");
    emptyLabel_->setAlignment(Qt::AlignCenter);

    content_ = new QWidget(stack_);
    title_ = new QLabel(content_);
    title_->setObjectName("detailTitle");
    category_ = new QLabel(content_);
    category_->setObjectName("hint");

    username_ = makeFieldValue(content_);
    password_ = new QLabel(content_);
    url_ = makeFieldValue(content_);
    notes_ = makeFieldValue(content_);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(12);
    form->addRow(makeFieldName("Username", content_), username_);
    form->addRow(makeFieldName("Password", content_), password_);
    form->addRow(makeFieldName("Website", content_), url_);
    form->addRow(makeFieldName("Notes", content_), notes_);

    auto* contentLayout = new QVBoxLayout(content_);
    contentLayout->addWidget(title_);
    contentLayout->addWidget(category_);
    contentLayout->addSpacing(16);
    contentLayout->addLayout(form);
    contentLayout->addStretch();

    stack_->addWidget(emptyLabel_);
    stack_->addWidget(content_);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 24, 24, 24);
    outer->addWidget(stack_);

    clear();
}

void EntryDetail::showEntry(const core::Entry& entry, const QString& categoryName) {
    title_->setText(QString::fromStdString(entry.title));
    category_->setText(categoryName.isEmpty() ? QString("No category") : categoryName);
    username_->setText(QString::fromStdString(entry.username));
    password_->setText(entry.password.empty() ? QString("(none)") : QString("••••••••"));
    url_->setText(QString::fromStdString(entry.url));
    notes_->setText(QString::fromStdString(entry.notes));
    stack_->setCurrentWidget(content_);
}

void EntryDetail::clear() {
    title_->clear();
    category_->clear();
    username_->clear();
    password_->clear();
    url_->clear();
    notes_->clear();
    stack_->setCurrentWidget(emptyLabel_);
}

}  // namespace vault::ui
