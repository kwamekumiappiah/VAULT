#include "ui/widgets/entry_detail.h"

#include <QFontMetrics>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <initializer_list>

#include "ui/widgets/countdown_bar.h"

namespace vault::ui {

namespace {

const char* const kPasswordMask = "••••••••";
const char* const kCopyText = "Copy";
const char* const kCopiedText = "Copied ✓";
constexpr int kRevealMs = 30'000;
constexpr int kCopiedFeedbackMs = 1'500;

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

QPushButton* makeSmallButton(const QString& text, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setObjectName("smallButton");
    return button;
}

// A Copy button wide enough for "Copied ✓", so the row doesn't shift when the text changes.
QPushButton* makeCopyButton(QWidget* parent) {
    QPushButton* button = makeSmallButton(kCopyText, parent);
    button->setMinimumWidth(button->fontMetrics().horizontalAdvance(kCopiedText) + 32);
    return button;
}

// Shows "Copied ✓" on the button for a moment. The timer is tied to the button, so it is
// cancelled automatically if the button is destroyed first.
void flashCopied(QPushButton* button) {
    button->setText(kCopiedText);
    QTimer::singleShot(kCopiedFeedbackMs, button, [button] { button->setText(kCopyText); });
}

// A value label followed by extra widgets (buttons, the reveal bar), on one line.
QWidget* makeRow(QWidget* parent, QLabel* value, std::initializer_list<QWidget*> extras) {
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(value, 1);
    for (QWidget* extra : extras) {
        layout->addWidget(extra, 0, Qt::AlignVCenter);
    }
    return row;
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
    password_->setObjectName("passwordValue");  // monospace font when revealed
    url_ = makeFieldValue(content_);
    notes_ = makeFieldValue(content_);

    copyUsername_ = makeCopyButton(content_);
    showPassword_ = makeSmallButton("Show", content_);
    copyPassword_ = makeCopyButton(content_);
    copyUrl_ = makeCopyButton(content_);

    revealBar_ = new CountdownBar(content_);
    revealBar_->setFixedSize(60, 4);
    revealBar_->setToolTip("Hides automatically");
    revealBar_->hide();

    revealAnimation_ = new QPropertyAnimation(revealBar_, "fraction", this);
    revealAnimation_->setEasingCurve(QEasingCurve::Linear);
    revealAnimation_->setStartValue(qreal(1));
    revealAnimation_->setEndValue(qreal(0));
    revealAnimation_->setDuration(kRevealMs);
    // One clock for the bar and the hiding: when the bar runs out, the password hides.
    connect(revealAnimation_, &QPropertyAnimation::finished, this, &EntryDetail::hidePassword);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(12);
    form->addRow(makeFieldName("Username", content_), makeRow(content_, username_, {copyUsername_}));
    form->addRow(makeFieldName("Password", content_),
                 makeRow(content_, password_, {revealBar_, showPassword_, copyPassword_}));
    form->addRow(makeFieldName("Website", content_), makeRow(content_, url_, {copyUrl_}));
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

    connect(copyUsername_, &QPushButton::clicked, this, [this] {
        flashCopied(copyUsername_);
        emit copyUsernameRequested();
    });
    connect(copyPassword_, &QPushButton::clicked, this, [this] {
        flashCopied(copyPassword_);
        emit copyPasswordRequested();
    });
    connect(copyUrl_, &QPushButton::clicked, this, [this] {
        flashCopied(copyUrl_);
        emit copyUrlRequested();
    });
    connect(showPassword_, &QPushButton::clicked, this, [this] {
        if (revealed_) {
            hidePassword();
        } else {
            emit revealPasswordRequested();
        }
    });

    clear();
}

void EntryDetail::showEntry(const core::Entry& entry, const QString& categoryName) {
    hasPassword_ = !entry.password.empty();
    hidePassword();  // a newly selected entry always starts hidden
    resetCopyButtons();

    title_->setText(QString::fromStdString(entry.title));
    category_->setText(categoryName.isEmpty() ? QString("No category") : categoryName);
    username_->setText(QString::fromStdString(entry.username));
    url_->setText(QString::fromStdString(entry.url));
    notes_->setText(QString::fromStdString(entry.notes));

    copyUsername_->setEnabled(!entry.username.empty());
    copyPassword_->setEnabled(hasPassword_);
    showPassword_->setEnabled(hasPassword_);
    copyUrl_->setEnabled(!entry.url.empty());

    stack_->setCurrentWidget(content_);
}

void EntryDetail::revealPassword(const QString& password) {
    password_->setText(password);
    revealed_ = true;
    showPassword_->setText("Hide");
    revealBar_->show();
    revealAnimation_->stop();
    revealAnimation_->start();
}

void EntryDetail::hidePassword() {
    revealAnimation_->stop();  // stop() does not emit finished, so this can't loop
    revealBar_->hide();
    revealed_ = false;
    password_->setText(hasPassword_ ? QString(kPasswordMask) : QString("(none)"));
    showPassword_->setText("Show");
}

void EntryDetail::clear() {
    hasPassword_ = false;
    hidePassword();  // stops any pending reveal
    resetCopyButtons();

    title_->clear();
    category_->clear();
    username_->clear();
    password_->clear();
    url_->clear();
    notes_->clear();

    stack_->setCurrentWidget(emptyLabel_);
}

void EntryDetail::resetCopyButtons() {
    copyUsername_->setText(kCopyText);
    copyPassword_->setText(kCopyText);
    copyUrl_->setText(kCopyText);
}

}  // namespace vault::ui
