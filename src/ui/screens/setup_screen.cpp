#include "ui/screens/setup_screen.h"
#include "ui/text.h"

#include <QComboBox>
#include <algorithm>

#include <QAction>
#include <QColor>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>
#include <string>

#include "core/master_password.h"
#include "core/password_basics.h"
#include "core/password_generator.h"
#include "core/strength.h"
#include "ui/caps_lock.h"
#include "ui/master_input.h"
#include "ui/generator_support.h"
#include "ui/glass.h"
#include "ui/language.h"
#include "ui/icons.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/overlay_scroll_bar.h"
#include "ui/widgets/toggle_switch.h"

namespace vault::ui {

namespace {

QLabel* text(const QString& words, const char* objectName, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

}  // namespace

SetupScreen::SetupScreen(QWidget* parent) : QWidget(parent) {
    auto* card = new QFrame;
    card_ = card;
    card->setObjectName("card");
    card->setFixedWidth(440);
    makeGlass(card);

    auto* logo = new QLabel(card);
    logo->setPixmap(iconPixmap("shield-check", QColor(palette::kColorCyan), 52));
    logo->setAlignment(Qt::AlignCenter);
    auto* title = new QLabel(Text::tr("Create your vault"), card);
    title->setObjectName("setupTitle");
    title->setAlignment(Qt::AlignCenter);
    auto* intro = text(Text::tr("Choose a master password. It's the only key to your vault, so make it long and "
                       "something only you know."),
                       "hint", card);
    intro->setAlignment(Qt::AlignCenter);

    // Master password, its strength, then the confirm box.
    password_ = passwordBox(Text::tr("Master password"), &passwordEye_);
    strengthBar_ = new StrengthBar(card);
    strengthLabel_ = new QLabel(card);
    strengthLabel_->setObjectName("generatorVerdict");
    auto* strengthRow = new QHBoxLayout;
    strengthRow->setSpacing(10);
    strengthRow->addWidget(strengthBar_, 1);
    strengthRow->addWidget(strengthLabel_);
    strengthHint_ = text(QString(), "strengthHint", card);
    strengthHint_->hide();
    confirm_ = passwordBox(Text::tr("Confirm master password"), &confirmEye_);
    matchNote_ = text(QString(), "setupNote", card);
    matchNote_->hide();
    capsNote_ = text(Text::tr("Caps Lock is on."), "setupNote", card);
    capsNote_->setProperty("warning", true);
    capsNote_->hide();

    // What has to be true before Create works.
    auto* needs = new QFrame(card);
    needs->setObjectName("setupNeeds");
    auto* needsLayout = new QVBoxLayout(needs);
    needsLayout->setContentsMargins(14, 10, 14, 10);
    needsLayout->setSpacing(6);
    longEnough_ = requirement(QString(Text::tr("At least %1 characters")).arg(core::kMinMasterLength), needs);
    strongEnough_ = requirement(QString(Text::tr("At least %1")).arg(strengthName(core::kMinMasterStrength)), needs);
    matches_ = requirement(Text::tr("Both boxes match"), needs);
    for (const Requirement* need : {&longEnough_, &strongEnough_, &matches_}) {
        needsLayout->addWidget(need->row);
    }

    // No recovery: said plainly, and acknowledged.
    auto* warning = new QFrame(card);
    warning->setObjectName("setupWarning");
    auto* warningIcon = new QLabel(warning);
    warningIcon->setPixmap(iconPixmap("shield-exclamation-point", QColor(palette::kWarning), 20));
    warningIcon->setAlignment(Qt::AlignTop);
    auto* warningText = text(Text::tr("VAULT can't reset or recover this password. If you forget it, your vault can't be "
                             "opened by anyone, including you."),
                             "setupWarningText", warning);
    understood_ = new ToggleSwitch(warning);
    auto* understoodText = new QLabel(Text::tr("I understand"), warning);
    understoodText->setObjectName("settingsRowTitle");
    understoodText->setBuddy(understood_);
    auto* warningTop = new QHBoxLayout;
    warningTop->setSpacing(10);
    warningTop->addWidget(warningIcon, 0, Qt::AlignTop);
    warningTop->addWidget(warningText, 1);
    auto* warningBottom = new QHBoxLayout;
    warningBottom->setContentsMargins(30, 0, 0, 0);
    warningBottom->setSpacing(10);
    warningBottom->addWidget(understood_);
    warningBottom->addWidget(understoodText, 1);
    auto* warningLayout = new QVBoxLayout(warning);
    warningLayout->setContentsMargins(14, 12, 14, 12);
    warningLayout->setSpacing(10);
    warningLayout->addLayout(warningTop);
    warningLayout->addLayout(warningBottom);

    createButton_ = new QPushButton(Text::tr("Create vault"), card);
    createButton_->setObjectName("primaryButton");
    createButton_->setCursor(Qt::PointingHandCursor);
    createButton_->setEnabled(false);

    problem_ = text(QString(), "setupNote", card);
    problem_->setProperty("warning", true);
    problem_->setAlignment(Qt::AlignCenter);
    problem_->hide();

    auto* column = new QVBoxLayout(card);
    column->setContentsMargins(36, 32, 36, 28);
    column->setSpacing(8);
    column->addWidget(logo);
    column->addSpacing(4);
    column->addWidget(title);
    column->addWidget(intro);
    column->addSpacing(14);
    column->addWidget(password_);
    column->addLayout(strengthRow);
    column->addWidget(strengthHint_);
    column->addSpacing(6);
    column->addWidget(confirm_);
    column->addWidget(matchNote_);
    column->addWidget(capsNote_);
    column->addSpacing(6);
    column->addWidget(needs);
    column->addSpacing(4);
    column->addWidget(warning);
    column->addSpacing(8);
    column->addWidget(problem_);
    column->addWidget(createButton_);
    // B1: moving to a new PC, or the vault file was lost: start from a backup instead.
    auto* restore = new QPushButton(Text::tr("Have a backup? Restore it"), card);
    restore->setObjectName("securityLink");
    restore->setCursor(Qt::PointingHandCursor);
    column->addWidget(restore, 0, Qt::AlignHCenter);
    connect(restore, &QPushButton::clicked, this, [this] {
        if (!busy_) {
            emit restoreRequested();
        }
    });
    // L3: the language, chosen before there is a vault (Settings has the same list).
    language_ = makeLanguagePicker(card);
    column->addSpacing(6);
    column->addWidget(language_, 0, Qt::AlignHCenter);
    connect(language_, &QComboBox::activated, this, [this] {
        if (!busy_) {
            emit languageChosen(language_->currentData().toString());
        }
    });

    // Centred; on a short window the card scrolls instead of being cut off.
    auto* holder = new QWidget;
    auto* holderLayout = new QVBoxLayout(holder);
    holderLayout->setContentsMargins(0, 16, 0, 16);
    holderLayout->addStretch();
    holderLayout->addWidget(card, 0, Qt::AlignHCenter);
    holderLayout->addStretch();
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("detailScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(holder);
    new OverlayScrollBar(scroll, this);  // VAULT's thin scrollbar that fades when not in use
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    connect(password_, &QLineEdit::textChanged, this, [this] { update(); });
    connect(confirm_, &QLineEdit::textChanged, this, [this] { update(); });
    connect(understood_, &ToggleSwitch::toggled, this, [this] { update(); });
    connect(password_, &QLineEdit::returnPressed, this, [this] { confirm_->setFocus(); });
    connect(confirm_, &QLineEdit::returnPressed, this, &SetupScreen::create);
    connect(createButton_, &QPushButton::clicked, this, &SetupScreen::create);
    update();
}

QLineEdit* SetupScreen::passwordBox(const QString& placeholder, QAction** eye) {
    auto* box = new QLineEdit(this);
    box->setObjectName("passwordEdit");
    box->setPlaceholderText(placeholder);
    box->setMaxLength(256);
    box->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
    *eye = box->addAction(icon("eye", QColor(palette::kTextSecondary), 16), QLineEdit::TrailingPosition);
    QAction* action = *eye;
    connect(action, &QAction::triggered, this,
            [this, box, action] { setVisible(box, action, box->echoMode() == QLineEdit::Password); });
    setVisible(box, action, false);
    box->installEventFilter(this);  // Caps Lock: checked on each key and when the box gets the cursor
    return box;
}

SetupScreen::Requirement SetupScreen::requirement(const QString& words, QWidget* parent) {
    Requirement need;
    need.row = new QWidget(parent);
    need.icon = new QLabel(need.row);
    need.icon->setFixedWidth(20);
    auto* label = new QLabel(words, need.row);
    label->setObjectName("setupNeed");
    need.text = label;
    auto* layout = new QHBoxLayout(need.row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(need.icon);
    layout->addWidget(label, 1);
    return need;
}

void SetupScreen::setMet(Requirement& need, bool met) {
    if (need.shown && need.met == met) {
        return;
    }
    if (need.shown) {
        crossFade(need.row);  // grey circle to green tick (and back) fades instead of popping
    }
    need.shown = true;
    need.met = met;
    need.icon->setPixmap(met ? iconPixmap("circle-check", QColor(palette::kSuccess), 16)
                             : iconPixmap("circle", QColor(palette::kTextMuted), 16));
    need.text->setProperty("met", met);  // green text when met
    need.text->style()->unpolish(need.text);
    need.text->style()->polish(need.text);
}

void SetupScreen::fitCard() {
    // Wrapped labels don't tell their layout how tall they get at this width, so ask the card's
    // layout for its height at its fixed width and keep the card at least that tall.
    card_->setMinimumHeight(card_->layout()->heightForWidth(card_->width()));
}

void SetupScreen::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    fitCard();
}

void SetupScreen::setVisible(QLineEdit* box, QAction* eye, bool visible) {
    box->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
    spaceOutDots(box);
    eye->setIcon(icon(visible ? "eye-off" : "eye", QColor(palette::kTextSecondary), 16));
    eye->setToolTip(visible ? Text::tr("Hide password") : Text::tr("Show password"));
}

// The password is scored through a temporary copy (normalized exactly as it will be used) that
// is wiped at once; only its length, strength and whether the boxes match are kept.
void SetupScreen::update() {
    if (busy_) {
        return;
    }
    std::string typed = masterPasswordBytes(password_);
    const std::size_t length = core::password_basics(typed).length;
    const core::StrengthReport report = passwordScorer().score(typed);
    std::string again = masterPasswordBytes(confirm_);
    const bool same = !again.empty() && again == typed;
    core::wipe_secret(again);
    core::wipe_secret(typed);
    const core::MasterCheck check = core::check_master_password(length, report.strength, same);

    const QColor colour = strengthColor(report.strength);
    strengthBar_->setLevel(length == 0 ? 0 : static_cast<int>(report.strength) + 1, colour, true);
    if (length == 0) {
        strengthLabel_->setText(Text::tr("No password yet"));
        strengthLabel_->setStyleSheet(QString("color: %1;").arg(QColor(palette::kTextMuted).name()));
    } else {
        strengthLabel_->setText(strengthName(report.strength));
        strengthLabel_->setStyleSheet(QString("color: %1;").arg(colour.name()));
    }
    const QString hint = length == 0 ? QString() : Text::tr(core::strength_hint(report).c_str());
    if (hint != strengthHint_->text()) {
        if (strengthHint_->isVisible() && !hint.isEmpty()) {
            crossFade(strengthHint_);
        }
        strengthHint_->setText(hint);
        strengthHint_->setVisible(!hint.isEmpty());
    }

    // Under the confirm box, once something is typed there.
    const QString note = confirm_->text().isEmpty() ? QString() : same ? QString(Text::tr("Matches.")) : QString(Text::tr("Doesn't match yet."));
    if (note != matchNote_->text()) {
        if (!note.isEmpty() && matchNote_->isVisible()) {
            crossFade(matchNote_);
        }
        matchNote_->setText(note);
        matchNote_->setProperty("warning", !same);
        matchNote_->setProperty("met", same);
        matchNote_->style()->unpolish(matchNote_);
        matchNote_->style()->polish(matchNote_);
        matchNote_->setVisible(!note.isEmpty());
    }

    setMet(longEnough_, check.long_enough);
    setMet(strongEnough_, check.strong_enough);
    setMet(matches_, check.matches);
    spaceOutDots(password_);
    spaceOutDots(confirm_);
    createButton_->setEnabled(check.ready() && understood_->isChecked());
    createButton_->setToolTip(createButton_->isEnabled() ? QString()
                              : check.ready()           ? QString(Text::tr("Turn on \"I understand\" first."))
                                                        : QString(Text::tr("Meet the three requirements first.")));
    fitCard();
}

void SetupScreen::updateCapsLock() {
    const bool on = (password_->hasFocus() || confirm_->hasFocus()) && capsLockOn();
    if (on != capsNote_->isVisible()) {
        capsNote_->setVisible(on);
    }
}

bool SetupScreen::eventFilter(QObject* watched, QEvent* event) {
    if (watched == password_ || watched == confirm_) {
        switch (event->type()) {
            case QEvent::KeyPress:
            case QEvent::KeyRelease:
            case QEvent::FocusIn:
            case QEvent::FocusOut:
                updateCapsLock();
                break;
            default:
                break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SetupScreen::create() {
    if (!createButton_->isEnabled() || busy_) {
        return;
    }
    problem_->hide();
    emit createRequested();  // AppWindow takes the password (takePassword), which empties the boxes
}

std::string SetupScreen::takePassword() {
    std::string password = takeMasterPassword(password_);
    confirm_->clear();
    return password;
}

void SetupScreen::setLanguage(const QString& code) {
    language_->setCurrentIndex(std::max(0, language_->findData(code)));
}

void SetupScreen::setBusy(bool busy) {
    busy_ = busy;
    password_->setEnabled(!busy);
    confirm_->setEnabled(!busy);
    understood_->setEnabled(!busy);
    language_->setEnabled(!busy);
    if (busy) {
        createButton_->setText(Text::tr("Creating your vault…"));
        createButton_->setEnabled(false);
    } else {
        createButton_->setText(Text::tr("Create vault"));
        update();  // enables Create again when everything is met
    }
}

void SetupScreen::showProblem(const QString& text) {
    setBusy(false);
    problem_->setText(text);
    problem_->show();
    fitCard();
}

void SetupScreen::reset() {
    problem_->hide();
    password_->clear();
    confirm_->clear();
    setVisible(password_, passwordEye_, false);
    setVisible(confirm_, confirmEye_, false);
    understood_->setCheckedNow(false);
    capsNote_->hide();
    update();
    password_->setFocus();
}

void SetupScreen::hideEvent(QHideEvent* event) {
    // Leaving the screen hides anything that was shown.
    setVisible(password_, passwordEye_, false);
    setVisible(confirm_, confirmEye_, false);
    QWidget::hideEvent(event);
}

}  // namespace vault::ui
