#include "ui/dialogs/delete_category_dialog.h"
#include "ui/text.h"

#include <QButtonGroup>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QRandomGenerator>
#include <cmath>

#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/widgets/countdown_bar.h"

namespace vault::ui {

namespace {

constexpr int kCategoryOnlyMs = 5000;  // the bar drains for 5 s: enough time to change your mind
constexpr int kWithItemsMs = 10000;    // and twice that when items are deleted for good
constexpr int kCodeLength = 10;        // the code to type before deleting items

// A new random code each time, so it has to be read and typed, not remembered or guessed.
// Capitals and digits only, without the easily confused 0/O, 1/I/L. (It protects against
// accidents, not attackers, so Qt's generator is enough; no secret depends on it.)
QString makeConfirmCode() {
    static const QString kAlphabet = QStringLiteral("ABCDEFGHJKMNPQRSTUVWXYZ23456789");
    QString code;
    for (int i = 0; i < kCodeLength; ++i) {
        code += kAlphabet[QRandomGenerator::global()->bounded(kAlphabet.size())];
    }
    return code;
}
constexpr int kFooterHeight = 40;      // both footer pages are this tall, so nothing jumps

QString quoted(const QString& text) {
    return QString::fromUtf8("“") + text + QString::fromUtf8("”");
}

QString itemsWord(int count) { return credentialsCount(count); }  // "1 credential", "3 credentials"

// "A, B, C and 2 more" (at most three titles, so the warning stays short).
QString listOf(const QStringList& titles) {
    const int shown = std::min<int>(titles.size(), 3);
    QString text;
    for (int i = 0; i < shown; ++i) {
        if (i > 0) {
            text += (i == shown - 1 && titles.size() <= 3) ? Text::tr(" and ") : ", ";
        }
        text += titles[i];
    }
    if (titles.size() > 3) {
        text += QString(Text::tr(" and %1 more")).arg(titles.size() - 3);
    }
    return text;
}

// A choice drawn as a card: a radio button with a one-line description under it. Clicking
// anywhere on the card picks it.
QFrame* makeChoiceCard(QRadioButton* radio, const QString& description, QWidget* parent) {
    auto* card = new QFrame(parent);
    card->setObjectName("choiceCard");
    card->setCursor(Qt::PointingHandCursor);
    auto* text = new QLabel(description, card);
    text->setObjectName("choiceText");
    text->setWordWrap(true);
    text->setContentsMargins(28, 0, 0, 0);  // lines up under the radio button's label
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(4);
    radio->setParent(card);
    layout->addWidget(radio);
    layout->addWidget(text);
    return card;
}

}  // namespace

DeleteCategoryDialog::DeleteCategoryDialog(const QString& name, const QStringList& itemTitles, QWidget* parent)
    : VaultDialog(parent), name_(name), itemCount_(itemTitles.size()) {
    setFixedWidth(460);

    auto* heading = new QLabel(QString(Text::tr("Delete %1?")).arg(quoted(name)), this);
    heading->setObjectName("dialogTitle");

    // --- The two choices ---
    onlyChoice_ = new QRadioButton(Text::tr("Delete this category only"), this);
    onlyChoice_->setObjectName("deleteChoice");
    onlyChoice_->setChecked(true);
    const QString onlyText =
        itemCount_ == 0 ? QString(Text::tr("It has no credentials."))
                        : Text::tr("Its %n credential(s) stay in your vault, under Uncategorized.", nullptr, itemCount_);
    onlyCard_ = makeChoiceCard(onlyChoice_, onlyText, this);

    withItemsChoice_ = new QRadioButton(Text::tr("Delete this category and its %n credential(s)", nullptr, itemCount_), this);
    withItemsChoice_->setObjectName("deleteChoice");
    withItemsCard_ = makeChoiceCard(withItemsChoice_, Text::tr("The credentials are deleted for good. This can't be undone."), this);
    withItemsCard_->setVisible(itemCount_ > 0);  // nothing to delete with it

    auto* group = new QButtonGroup(this);  // only one choice at a time
    group->addButton(onlyChoice_);
    group->addButton(withItemsChoice_);
    onlyCard_->installEventFilter(this);
    withItemsCard_->installEventFilter(this);

    // --- The warning and the typed check (with the items only) ---
    dangerBox_ = new QWidget(this);
    dangerBox_->setObjectName("dangerBox");
    dangerBox_->setAttribute(Qt::WA_StyledBackground);
    auto* warnIcon = new QLabel(dangerBox_);
    warnIcon->setPixmap(iconPixmap("trash", QColor(palette::kDanger), 18));
    warnIcon->setAlignment(Qt::AlignTop);
    auto* warnText = new QLabel(QString(Text::tr("This permanently deletes %1 and its %2: %3."))
                                    .arg(quoted(name))
                                    .arg(itemsWord(itemCount_))
                                    .arg(listOf(itemTitles)),
                                dangerBox_);
    warnText->setObjectName("dangerText");
    warnText->setWordWrap(true);
    auto* warnRow = new QHBoxLayout;
    warnRow->setSpacing(10);
    warnRow->addWidget(warnIcon, 0, Qt::AlignTop);
    warnRow->addWidget(warnText, 1);

    code_ = makeConfirmCode();
    auto* typeLabel = new QLabel(Text::tr("Type this code to confirm:"), dangerBox_);
    typeLabel->setObjectName("confirmLabel");
    auto* codeLabel = new QLabel(code_, dangerBox_);  // not selectable, so it can't be copied
    codeLabel->setObjectName("confirmCode");
    auto* typeRow = new QHBoxLayout;
    typeRow->setSpacing(10);
    typeRow->addWidget(typeLabel);
    typeRow->addWidget(codeLabel);
    typeRow->addStretch();
    confirmEdit_ = new QLineEdit(dangerBox_);
    confirmEdit_->setObjectName("confirmEdit");
    confirmEdit_->setPlaceholderText(QString(Text::tr("%1 characters")).arg(kCodeLength));
    confirmEdit_->setMaxLength(kCodeLength);
    confirmEdit_->setContextMenuPolicy(Qt::NoContextMenu);  // typed, not pasted
    confirmEdit_->setFixedHeight(38);
    auto* fieldHolder = new QWidget(dangerBox_);  // the shake moves the field inside this
    fieldHolder->setFixedHeight(38);
    confirmEdit_->setParent(fieldHolder);

    auto* dangerLayout = new QVBoxLayout(dangerBox_);
    dangerLayout->setContentsMargins(14, 12, 14, 14);
    dangerLayout->setSpacing(8);
    dangerLayout->addLayout(warnRow);
    dangerLayout->addSpacing(2);
    dangerLayout->addLayout(typeRow);
    dangerLayout->addWidget(fieldHolder);

    // --- Footer, page 0: Cancel / Delete ---
    auto* cancelButton = new QPushButton(Text::tr("Cancel"), this);
    cancelButton->setDefault(true);  // Enter = Cancel: deleting always needs a deliberate click
    deleteButton_ = new QPushButton(Text::tr("Delete"), this);
    deleteButton_->setObjectName("dangerButton");
    deleteButton_->setAutoDefault(false);
    auto* choosePage = new QWidget(this);
    auto* chooseRow = new QHBoxLayout(choosePage);
    chooseRow->setContentsMargins(0, 0, 0, 0);
    chooseRow->addStretch();
    chooseRow->addWidget(cancelButton);
    chooseRow->addWidget(deleteButton_);

    // --- Footer, page 1: the draining bar ---
    countdownText_ = new QLabel(this);
    countdownText_->setObjectName("countdownText");
    bar_ = new CountdownBar(this);
    bar_->setFillColor(QColor(palette::kDanger));
    bar_->setMinimumWidth(0);
    bar_->setMaximumWidth(QWIDGETSIZE_MAX);
    stopButton_ = new QPushButton(Text::tr("Cancel"), this);
    stopButton_->setAutoDefault(false);
    auto* countPage = new QWidget(this);
    auto* countText = new QVBoxLayout;
    countText->setSpacing(6);
    countText->addWidget(countdownText_);
    countText->addWidget(bar_);
    auto* countRow = new QHBoxLayout(countPage);
    countRow->setContentsMargins(0, 0, 0, 0);
    countRow->setSpacing(14);
    countRow->addLayout(countText, 1);
    countRow->addWidget(stopButton_);

    footer_ = new QStackedWidget(this);
    footer_->setFixedHeight(kFooterHeight);
    footer_->addWidget(choosePage);
    footer_->addWidget(countPage);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addSpacing(2);
    layout->addWidget(onlyCard_);
    layout->addWidget(withItemsCard_);
    layout->addWidget(dangerBox_);
    layout->addSpacing(8);
    layout->addWidget(footer_);

    // The countdown: the bar drains from full to empty; the text counts the seconds down.
    countdown_ = new QVariantAnimation(this);
    countdown_->setStartValue(1.0);
    countdown_->setEndValue(0.0);  // linear: every second takes the same width
    connect(countdown_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const qreal left = value.toReal();
        bar_->setFraction(left);
        const int seconds = static_cast<int>(std::ceil(left * countdown_->duration() / 1000.0));
        countdownText_->setText(choice_ == Choice::WithItems
                                    ? QString(Text::tr("Permanently deleting %1 and %2 in %3 s…"))
                                          .arg(quoted(name_)).arg(itemsWord(itemCount_)).arg(seconds)
                                    : QString(Text::tr("Deleting %1 in %2 s…")).arg(quoted(name_)).arg(seconds));
    });
    connect(countdown_, &QVariantAnimation::finished, this, [this] {
        counting_ = false;
        accept();  // the bar ran out: now it really happens
    });

    // The typed check shakes when Enter is pressed on the wrong name.
    shake_ = new QVariantAnimation(this);
    shake_->setDuration(motion::kEmphasis);
    shake_->setStartValue(0);
    shake_->setKeyValueAt(0.15, 6);
    shake_->setKeyValueAt(0.35, -6);
    shake_->setKeyValueAt(0.55, 4);
    shake_->setKeyValueAt(0.75, -3);
    shake_->setEndValue(0);
    connect(shake_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& offset) { confirmEdit_->move(shakeBaseX_ + offset.toInt(), 0); });

    connect(onlyChoice_, &QRadioButton::toggled, this, &DeleteCategoryDialog::updateChoice);
    connect(withItemsChoice_, &QRadioButton::toggled, this, &DeleteCategoryDialog::updateChoice);
    connect(confirmEdit_, &QLineEdit::textChanged, this, &DeleteCategoryDialog::updateChoice);
    connect(confirmEdit_, &QLineEdit::returnPressed, this, [this] {
        if (typedNameMatches()) {
            startCountdown();  // the name was typed on purpose: Enter may start the countdown
        } else {
            shakeConfirmField();
        }
    });
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(deleteButton_, &QPushButton::clicked, this, &DeleteCategoryDialog::startCountdown);
    connect(stopButton_, &QPushButton::clicked, this, &DeleteCategoryDialog::stopCountdown);

    // The field fills its holder (resized with the dialog); keep it there between shakes.
    fieldHolder->installEventFilter(this);
    updateChoice();
    cancelButton->setFocus();
}

bool DeleteCategoryDialog::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonRelease && !counting_) {
        if (watched == onlyCard_) {
            onlyChoice_->setChecked(true);
        } else if (watched == withItemsCard_) {
            withItemsChoice_->setChecked(true);
        }
    }
    if (event->type() == QEvent::Resize && watched == confirmEdit_->parentWidget()) {
        confirmEdit_->setGeometry(0, 0, confirmEdit_->parentWidget()->width(), confirmEdit_->height());
    }
    return VaultDialog::eventFilter(watched, event);
}

bool DeleteCategoryDialog::typedNameMatches() const {
    return confirmEdit_->text().trimmed().toUpper() == code_;  // the code is all capitals
}

void DeleteCategoryDialog::updateChoice() {
    choice_ = withItemsChoice_->isChecked() ? Choice::WithItems : Choice::CategoryOnly;
    const bool withItems = choice_ == Choice::WithItems;
    for (QFrame* card : {onlyCard_, withItemsCard_}) {
        card->setProperty("chosen", card == (withItems ? withItemsCard_ : onlyCard_));
        card->setProperty("danger", card == withItemsCard_);
        card->style()->unpolish(card);  // apply the changed properties
        card->style()->polish(card);
    }
    if (dangerBox_->isHidden() == withItems) {  // (isHidden: works before the dialog is shown, too)
        dangerBox_->setVisible(withItems);
        adjustSize();  // the dialog grows or shrinks to fit
        if (withItems) {
            confirmEdit_->setFocus();
        }
    }
    deleteButton_->setEnabled(!withItems || typedNameMatches());
    deleteButton_->setText(withItems ? Text::tr("Delete %n credential(s)", nullptr, itemCount_) : QString(Text::tr("Delete")));
}

void DeleteCategoryDialog::startCountdown() {
    if (counting_ || !deleteButton_->isEnabled()) {
        return;
    }
    counting_ = true;
    onlyCard_->setEnabled(false);
    withItemsCard_->setEnabled(false);
    confirmEdit_->setEnabled(false);
    footer_->setCurrentIndex(1);
    stopButton_->setDefault(true);  // now Enter stops it too
    stopButton_->setFocus();
    countdown_->setDuration(choice_ == Choice::WithItems ? kWithItemsMs : kCategoryOnlyMs);
    countdown_->start();
}

void DeleteCategoryDialog::stopCountdown() {
    if (!counting_) {
        return;
    }
    counting_ = false;
    countdown_->stop();
    bar_->setFraction(1.0);
    onlyCard_->setEnabled(true);
    withItemsCard_->setEnabled(true);
    confirmEdit_->setEnabled(true);
    stopButton_->setDefault(false);
    footer_->setCurrentIndex(0);
    if (choice_ == Choice::WithItems) {
        confirmEdit_->setFocus();
    } else {
        deleteButton_->setFocus();
    }
}

void DeleteCategoryDialog::shakeConfirmField() {
    if (motion::enabled()) {
        shakeBaseX_ = 0;
        shake_->stop();
        shake_->start();
    }
}

void DeleteCategoryDialog::reject() {
    if (counting_) {
        stopCountdown();  // Esc or ✕ while the bar drains: stop, and stay open
        return;
    }
    VaultDialog::reject();
}

void DeleteCategoryDialog::done(int result) {
    if (counting_ && result != Accepted) {
        stopCountdown();
        return;
    }
    VaultDialog::done(result);
}

}  // namespace vault::ui
