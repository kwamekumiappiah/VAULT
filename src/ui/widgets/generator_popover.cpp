#include "ui/widgets/generator_popover.h"
#include "ui/text.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "ui/generator_support.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/widgets/flow_box.h"

namespace vault::ui {

namespace {

constexpr int kWidth = 380;
constexpr int kDrop = 8;  // px: it drops this far into place while fading in
constexpr int kGap = 6;   // px between the field and the popover

}  // namespace

GeneratorPopover::GeneratorPopover(QWidget* window) : QFrame(window) {
    setObjectName("filterDropdown");  // the same panel look as the filter dropdowns
    setFocusPolicy(Qt::StrongFocus);
    setFixedWidth(kWidth);
    hide();

    auto* heading = new QLabel(Text::tr("GENERATE A PASSWORD"), this);
    heading->setObjectName("dropHeading");

    // Strong | Memorable | PIN
    modes_ = new QButtonGroup(this);
    auto* modeRow = new QHBoxLayout;
    modeRow->setSpacing(8);
    for (const auto& [name, mode] : {std::pair{Text::tr("Strong"), Mode::Password}, std::pair{Text::tr("Memorable"), Mode::Passphrase},
                                     std::pair{Text::tr("PIN"), Mode::Pin}}) {
        auto* pill = new QPushButton(name, this);
        pill->setObjectName("optionPill");
        pill->setCheckable(true);
        pill->setFixedHeight(28);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setFocusPolicy(Qt::NoFocus);
        modes_->addButton(pill, static_cast<int>(mode));
        modeRow->addWidget(pill);
    }
    modeRow->addStretch();
    connect(modes_, &QButtonGroup::idClicked, this, [this](int id) { chooseMode(static_cast<Mode>(id)); });

    // Length
    lengthName_ = new QLabel(this);
    lengthName_->setObjectName("generatorRule");
    lengthBox_ = new NumberBox(this);
    lengthBox_->setFixedSize(40, 28);
    lengthBox_->onValue = [this](int value) { setLength(value); };
    lengthValue_ = new QLabel(this);
    lengthValue_->setObjectName("generatorRule");
    lengthHost_ = new QWidget(this);
    auto* lengthRow = new QHBoxLayout(lengthHost_);
    lengthRow->setContentsMargins(0, 0, 0, 0);
    lengthRow->setSpacing(8);
    lengthRow->addWidget(lengthName_);
    lengthRow->addStretch();
    lengthRow->addWidget(lengthBox_);
    lengthRow->addWidget(lengthValue_);
    slider_ = new QSlider(Qt::Horizontal, this);
    slider_->setObjectName("generatorSlider");
    slider_->setCursor(Qt::PointingHandCursor);
    slider_->setFocusPolicy(Qt::NoFocus);
    connect(slider_, &QSlider::valueChanged, this, [this](int value) {
        if (!syncing_) {
            setLength(value);
        }
    });

    // The kinds of characters (Strong only). The last one on can't be switched off.
    kinds_ = new QWidget(this);
    kindButtons_ = new QButtonGroup(this);
    kindButtons_->setExclusive(false);
    auto* kindRow = new QHBoxLayout(kinds_);
    kindRow->setContentsMargins(0, 0, 0, 0);
    kindRow->setSpacing(8);
    const QString kindNames[] = {Text::tr("A–Z"), Text::tr("a–z"), QStringLiteral("0–9"), QStringLiteral("!@#")};
    for (int i = 0; i < 4; ++i) {
        auto* pill = new QPushButton(kindNames[i], kinds_);
        pill->setObjectName("optionPill");
        pill->setCheckable(true);
        pill->setFixedHeight(28);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setFocusPolicy(Qt::NoFocus);
        kindButtons_->addButton(pill, i);
        kindRow->addWidget(pill);
    }
    kindRow->addStretch();
    connect(kindButtons_, &QButtonGroup::idToggled, this, [this](int id, bool on) {
        if (syncing_) {
            return;
        }
        bool* kinds[] = {&options_.uppercase, &options_.lowercase, &options_.digits, &options_.symbols};
        *kinds[id] = on;
        syncControls();
        optionsTouched();
    });

    // The password with ⟳, then its strength
    auto* field = new QFrame(this);
    field->setObjectName("generatedField");
    password_ = new QLabel(field);
    password_->setObjectName("popoverPassword");
    password_->setTextFormat(Qt::RichText);
    password_->setWordWrap(true);
    password_->setMinimumHeight(40);
    auto* again = new QToolButton(field);
    again->setObjectName("generatorFieldButton");
    again->setIcon(icon("refresh-cw", QColor(palette::kTextSecondary), 18));
    again->setIconSize(QSize(18, 18));
    again->setFixedSize(34, 34);
    again->setToolTip(Text::tr("Generate another"));
    again->setCursor(Qt::PointingHandCursor);
    again->setFocusPolicy(Qt::NoFocus);
    connect(again, &QToolButton::clicked, this, [this] { generate(); });
    auto* fieldLayout = new QHBoxLayout(field);
    fieldLayout->setContentsMargins(14, 6, 6, 6);
    fieldLayout->addWidget(password_, 1);
    fieldLayout->addWidget(again, 0, Qt::AlignVCenter);

    staleNote_ = new QLabel(this);
    staleNote_->setObjectName("fieldNote");
    staleNote_->setWordWrap(true);
    staleNote_->hide();

    bar_ = new StrengthBar(this);
    bar_->setFixedHeight(8);
    verdict_ = new QLabel(this);
    verdict_->setObjectName("generatorRule");
    auto* strengthRow = new QHBoxLayout;
    strengthRow->setSpacing(10);
    strengthRow->addWidget(bar_, 1);
    strengthRow->addWidget(verdict_);

    // Cancel | Use password
    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    cancel->setAutoDefault(false);
    cancel->setCursor(Qt::PointingHandCursor);
    connect(cancel, &QPushButton::clicked, this, &GeneratorPopover::dismiss);
    useButton_ = new QPushButton(Text::tr("Use password"), this);
    useButton_->setObjectName("primaryButton");
    useButton_->setCursor(Qt::PointingHandCursor);
    connect(useButton_, &QPushButton::clicked, this, [this] {
        if (current_.empty()) {
            return;
        }
        const QString password = QString::fromStdString(current_);
        if (onUseMade) {
            const core::Strength strength = core::strength_for(entropy_);
            const int size = QString::fromStdString(current_).size();
            QString shape;
            if (activeRule_ >= 0) {
                const SavedRules& rule = rules_[static_cast<std::size_t>(activeRule_)];
                shape = rule.kind == SavedRules::Kind::Words ? QString(Text::tr("%1 words")).arg(rule.passphrase.words)
                        : rule.kind == SavedRules::Kind::Pin ? QString(Text::tr("%1 digits")).arg(size)
                                                             : QString(Text::tr("%1 characters")).arg(size);
                shape += Text::tr(" \u00b7 ") + rule.name;
            } else {
                shape = mode_ == Mode::Passphrase ? QString(Text::tr("%1 words \u00b7 Memorable")).arg(passphrase_.words)
                        : mode_ == Mode::Pin      ? QString(Text::tr("%1 digits \u00b7 PIN")).arg(size)
                                                  : QString(Text::tr("%1 characters \u00b7 Strong")).arg(size);
            }
            onUseMade(current_, shape, strength);
        }
        dismiss();
        emit used(password);
    });
    // More options…: the full Password Generator page, for this credential.
    auto* more = new QPushButton(Text::tr("More options\u2026"), this);
    more->setObjectName("clearHistory");  // the same quiet text button as "Save Rules"
    more->setIcon(icon("sliders-horizontal", QColor(palette::kColorSky), 16));
    more->setCursor(Qt::PointingHandCursor);
    more->setAutoDefault(false);
    more->setToolTip(Text::tr("Open the full Password Generator for this credential. Your changes here are kept."));
    connect(more, &QPushButton::clicked, this, [this] {
        dismiss();
        emit moreRequested();
    });
    auto* headingRow = new QHBoxLayout;
    headingRow->setContentsMargins(0, 0, 0, 0);
    headingRow->addWidget(heading);
    headingRow->addStretch();
    headingRow->addWidget(more);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(useButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);
    layout->addLayout(headingRow);
    layout->addLayout(modeRow);
    // Your saved rules (filled in by setSavedRules; hidden when there are none).
    rulesHost_ = new QWidget(this);
    auto* rulesLayout = new QVBoxLayout(rulesHost_);
    rulesLayout->setContentsMargins(0, 0, 0, 0);
    rulesLayout->setSpacing(6);
    rulesHost_->hide();
    layout->addWidget(rulesHost_);
    ruleNote_ = new QLabel(Text::tr("Using your saved rules. Change them on the Password Generator page."), this);
    ruleNote_->setObjectName("generatorCaption");
    ruleNote_->setWordWrap(true);
    ruleNote_->hide();
    layout->addWidget(ruleNote_);
    layout->addSpacing(2);
    layout->addWidget(lengthHost_);
    layout->addWidget(slider_);
    layout->addWidget(kinds_);
    layout->addWidget(field);
    layout->addWidget(staleNote_);
    layout->addLayout(strengthRow);
    layout->addStretch(1);  // spare room (a shorter choice) goes here, so the buttons stay at the bottom
    layout->addLayout(buttons);

    // Fades in while dropping into place (kFast), like the filter dropdowns.
    auto* fade = new QGraphicsOpacityEffect(this);
    fade->setOpacity(1.0);
    setGraphicsEffect(fade);
    opening_ = new QVariantAnimation(this);
    opening_->setDuration(motion::kFast);
    opening_->setEasingCurve(motion::easing());
    opening_->setStartValue(0.0);
    opening_->setEndValue(1.0);
    connect(opening_, &QVariantAnimation::valueChanged, this, [this, fade](const QVariant& value) {
        const qreal t = value.toReal();
        fade->setOpacity(t);
        move(x(), targetY_ - static_cast<int>(kDrop * (1.0 - t)));
    });

    // A new password scrambles into place (kShowpiece), as on the Generator page. The random
    // characters are decoration only, never the password.
    scramble_ = new QVariantAnimation(this);
    scramble_->setDuration(motion::kShowpiece);
    scramble_->setStartValue(0.0);
    scramble_->setEndValue(1.0);
    connect(scramble_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        if (current_.empty()) {
            return;
        }
        const QString real = QString::fromStdString(current_);
        const int settled = static_cast<int>(std::floor(value.toReal() * real.size()));
        static const QString noise = "ABCDEFGHJKMNPQRSTUVWXYZabcdefghjkmnpqrstuvwxyz23456789#$%&*@!";
        QString shown = real.left(settled);
        for (int i = settled; i < real.size(); ++i) {
            const QChar c = real[i];
            shown += c.isSpace() || c == '-' ? c : noise[QRandomGenerator::global()->bounded(noise.size())];
        }
        password_->setText(colouredHtml(shown, mode_ != Mode::Passphrase));
    });
    connect(scramble_, &QVariantAnimation::finished, this, &GeneratorPopover::showPassword);

    chooseMode(Mode::Password);
}

GeneratorPopover::~GeneratorPopover() {
    wipe();
}

void GeneratorPopover::open(QWidget* anchor, QWidget* toggle) {
    anchor_ = anchor;
    toggle_ = toggle;
    fixedHeight_ = tallestHeight();  // one size for every choice, while it is open
    raise();
    show();
    place(true);
    qApp->installEventFilter(this);  // a click anywhere else closes it
    setFocus();
    generate();

    auto* fade = static_cast<QGraphicsOpacityEffect*>(graphicsEffect());
    opening_->stop();
    if (motion::enabled()) {
        fade->setOpacity(0.0);
        move(x(), targetY_ - kDrop);
        opening_->start();
    } else {
        fade->setOpacity(1.0);
    }
}

void GeneratorPopover::dismiss() {
    if (!isVisible()) {
        wipe();
        return;
    }
    qApp->removeEventFilter(this);
    opening_->stop();
    scramble_->stop();
    hide();
    wipe();
    if (anchor_ && anchor_->isVisible() && anchor_->window()->isActiveWindow()) {
        anchor_->setFocus();
    }
}

void GeneratorPopover::wipe() {
    core::wipe_secret(current_);
    if (password_ != nullptr) {
        password_->clear();
    }
}

void GeneratorPopover::setSavedRules(std::vector<SavedRules> rules) {
    // Keep the chosen rule if it still exists (by name); otherwise go back to the mode pills.
    const QString chosen = activeRule_ >= 0 ? rules_[static_cast<std::size_t>(activeRule_)].name : QString();
    rules_ = std::move(rules);
    activeRule_ = -1;
    for (std::size_t i = 0; i < rules_.size(); ++i) {
        if (!chosen.isEmpty() && rules_[i].name == chosen) {
            activeRule_ = static_cast<int>(i);
        }
    }
    // Rebuild the pills.
    auto* layout = static_cast<QVBoxLayout*>(rulesHost_->layout());
    while (QLayoutItem* item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    delete ruleButtons_;
    ruleButtons_ = new QButtonGroup(this);
    rulesHost_->setVisible(!rules_.empty());
    if (!rules_.empty()) {
        auto* caption = new QLabel(Text::tr("Your rules"), rulesHost_);
        caption->setObjectName("generatorCaption");
        layout->addWidget(caption);
        auto* flow = new FlowBox(rulesHost_, 8);
        for (std::size_t i = 0; i < rules_.size(); ++i) {
            auto* pill = new QPushButton(rules_[i].name);
            pill->setObjectName("optionPill");
            pill->setCheckable(true);
            pill->setFixedHeight(28);
            pill->setCursor(Qt::PointingHandCursor);
            pill->setFocusPolicy(Qt::NoFocus);
            ruleButtons_->addButton(pill, static_cast<int>(i));
            flow->add(pill);
        }
        layout->addWidget(flow);
        connect(ruleButtons_, &QButtonGroup::idClicked, this, &GeneratorPopover::chooseRule);
    }
    syncControls();
}

void GeneratorPopover::setDefaults(const QString& preset, int length, int words) {
    options_.length = length;
    passphrase_.words = words;
    activeRule_ = -1;
    mode_ = preset == Text::tr("Memorable") ? Mode::Passphrase : preset == "PIN" ? Mode::Pin : Mode::Password;
    for (std::size_t i = 0; i < rules_.size(); ++i) {
        if (rules_[i].name == preset) {
            activeRule_ = static_cast<int>(i);
        }
    }
    core::wipe_secret(current_);  // the next open makes a password with these
    syncControls();
}

void GeneratorPopover::chooseRule(int index) {
    activeRule_ = index;
    syncControls();
    optionsTouched();
}

bool GeneratorPopover::showsWords() const {
    if (activeRule_ >= 0) {
        return rules_[static_cast<std::size_t>(activeRule_)].kind == SavedRules::Kind::Words;
    }
    return mode_ == Mode::Passphrase;
}

void GeneratorPopover::chooseMode(Mode mode) {
    activeRule_ = -1;
    mode_ = mode;
    syncControls();
    optionsTouched();
}

void GeneratorPopover::setLength(int value) {
    int& target = mode_ == Mode::Passphrase ? passphrase_.words : mode_ == Mode::Pin ? pinLength_ : options_.length;
    if (target == value) {
        return;
    }
    target = value;
    syncControls();
    optionsTouched();
}

void GeneratorPopover::optionsTouched() {
    if (current_.empty()) {
        staleNote_->hide();
        return;
    }
    staleNote_->setText(Text::tr("Options changed. Use the refresh button to make a password with them."));
    staleNote_->show();
    if (isVisible()) {
        place();
    }
}

void GeneratorPopover::syncControls() {
    syncing_ = true;
    // A saved rule in use: no mode pill is lit, and its own length and kinds apply.
    const bool usingRule = activeRule_ >= 0;
    modes_->setExclusive(false);
    for (QAbstractButton* pill : modes_->buttons()) {
        pill->setChecked(!usingRule && modes_->id(pill) == static_cast<int>(mode_));
    }
    modes_->setExclusive(true);
    if (ruleButtons_ != nullptr) {
        for (QAbstractButton* pill : ruleButtons_->buttons()) {
            pill->setChecked(ruleButtons_->id(pill) == activeRule_);
        }
    }
    ruleNote_->setVisible(usingRule);
    lengthHost_->setVisible(!usingRule);
    slider_->setVisible(!usingRule);
    const bool kinds[] = {options_.uppercase, options_.lowercase, options_.digits, options_.symbols};
    const int on = int{kinds[0]} + int{kinds[1]} + int{kinds[2]} + int{kinds[3]};
    for (int i = 0; i < 4; ++i) {
        QAbstractButton* pill = kindButtons_->button(i);
        pill->setChecked(kinds[i]);
        const bool last = on == 1 && kinds[i];
        pill->setEnabled(!last);
        pill->setToolTip(last ? Text::tr("At least one kind of character must stay on") : QString());
    }
    kinds_->setVisible(!usingRule && mode_ == Mode::Password);

    int low = core::kMinPasswordLength;
    int high = core::kMaxPasswordLength;
    int value = options_.length;
    QString name = Text::tr("Length");
    QString unit = "characters";
    if (mode_ == Mode::Passphrase) {
        low = core::kMinWords;
        high = core::kMaxWords;
        value = passphrase_.words;
        name = Text::tr("Words");
        unit = "words";
    } else if (mode_ == Mode::Pin) {
        low = core::kMinPinLength;
        high = core::kMaxPinLength;
        value = pinLength_;
        name = Text::tr("Digits");
        unit = "digits";
    }
    slider_->setRange(low, high);
    slider_->setValue(value);
    lengthName_->setText(name);
    lengthValue_->setText(unit);
    lengthBox_->setRange(low, high);
    lengthBox_->setValue(value);
    syncing_ = false;
    if (isVisible()) {
        place();  // the kinds row may have appeared or gone
    }
}

void GeneratorPopover::generate(bool animate) {
    staleNote_->hide();
    core::GeneratedPassword result;
    if (activeRule_ >= 0) {
        result = generateWith(rules_[static_cast<std::size_t>(activeRule_)]);
    } else if (mode_ == Mode::Password) {
        result = core::generate_password(options_);
    } else if (mode_ == Mode::Pin) {
        result = core::generate_pin(pinLength_);
    } else {
        result = core::generate_passphrase(passphrase_, effWordList());
    }
    wipe();
    if (result.error != core::GeneratorError::None) {
        password_->setText(Text::tr("Couldn't make a password with these options."));
        useButton_->setEnabled(false);
        bar_->setLevel(0, QColor(palette::kTextMuted), false);
        verdict_->clear();
        return;
    }
    current_ = std::move(result.password);
    entropy_ = result.entropy_bits;
    useButton_->setEnabled(true);
    scramble_->stop();
    if (animate && motion::enabled() && isVisible()) {
        scramble_->start();
    } else {
        showPassword();
    }
    const core::Strength strength = core::strength_for(entropy_);
    bar_->setLevel(static_cast<int>(strength) + 1, strengthColor(strength), isVisible());
    verdict_->setText(strengthName(strength));
    verdict_->setStyleSheet(QString("color: %1;").arg(strengthColor(strength).name()));
}

void GeneratorPopover::showPassword() {
    password_->setText(current_.empty() ? QString()
                                        : colouredHtml(QString::fromStdString(current_), !showsWords()));
}

int GeneratorPopover::neededHeight() {
    layout()->activate();
    return layout()->hasHeightForWidth() ? layout()->heightForWidth(kWidth) : layout()->sizeHint().height();
}

int GeneratorPopover::tallestHeight() {
    // Try each choice in turn (while hidden, so nothing shows), with the note that can appear.
    const Mode mode = mode_;
    const int rule = activeRule_;
    const bool staleShown = !staleNote_->isHidden();
    const QString staleText = staleNote_->text();
    staleNote_->setText(Text::tr("Options changed. Use the refresh button to make a password with them."));
    int tallest = 0;
    for (const Mode each : {Mode::Password, Mode::Passphrase, Mode::Pin}) {
        mode_ = each;
        activeRule_ = -1;
        syncControls();
        staleNote_->show();
        tallest = std::max(tallest, neededHeight());
    }
    for (std::size_t i = 0; i < rules_.size(); ++i) {
        activeRule_ = static_cast<int>(i);
        syncControls();
        staleNote_->show();
        tallest = std::max(tallest, neededHeight());
    }
    mode_ = mode;
    activeRule_ = rule;
    syncControls();
    staleNote_->setText(staleText);
    staleNote_->setVisible(staleShown);
    return tallest;
}

void GeneratorPopover::place(bool decide) {
    QWidget* host = parentWidget();
    if (host == nullptr || !anchor_) {
        return;
    }
    // Its fixed size, unless the current choice really needs more (e.g. a very long passphrase).
    const int height = std::max(fixedHeight_, neededHeight());
    // Right edges lined up with the field; below it, or above it if there was no room below
    // when it opened. It stays on that side.
    const QPoint fieldTop = anchor_->mapTo(host, QPoint(anchor_->width(), 0));
    const int below = fieldTop.y() + anchor_->height() + kGap;
    const int aboveY = fieldTop.y() - kGap - height;
    if (decide) {
        above_ = !(below + height <= host->height() - 8 || aboveY < 8);
    }
    int y = above_ ? aboveY : below;
    y = std::max(8, std::min(y, host->height() - 8 - height));  // never past the window's edges
    const int x = std::clamp(fieldTop.x() - kWidth, 8, std::max(8, host->width() - kWidth - 8));
    targetY_ = y;
    setGeometry(x, opening_->state() == QAbstractAnimation::Running ? this->y() : y, kWidth, height);
}

void GeneratorPopover::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Escape:
        dismiss();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        useButton_->click();
        return;
    default:
        QFrame::keyPressEvent(event);
    }
}

void GeneratorPopover::mousePressEvent(QMouseEvent* event) {
    // A click on an empty part of the panel stays here: without this Qt hands it on to the window
    // behind, which would treat it as its own click.
    event->accept();
}

bool GeneratorPopover::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* widget = static_cast<QWidget*>(watched);
        const QPoint at = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
        const bool insidePanel = rect().contains(mapFromGlobal(at));  // also a click passed on to the window behind
        if (widget != this && !isAncestorOf(widget) && !insidePanel) {
            const bool onToggle = toggle_ && toggle_->rect().contains(toggle_->mapFromGlobal(at));
            dismiss();
            return onToggle;  // a click on the 🎲 that opened it only closes it (no reopening)
        }
    }
    if ((event->type() == QEvent::Resize || event->type() == QEvent::Move) && watched == window()) {
        dismiss();  // the field moved away from under it
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace vault::ui
