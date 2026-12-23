#include "ui/screens/generator_page.h"
#include "ui/text.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QDateTime>
#include <QEnterEvent>
#include <QFile>
#include <QFrame>
#include <QEvent>
#include <QScrollBar>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QPropertyAnimation>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QShortcut>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QResizeEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>
#include <tuple>

#include "ui/generator_support.h"
#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/widgets/countdown_bar.h"
#include "ui/widgets/flow_box.h"
#include "ui/widgets/overlay_scroll_bar.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kRightColumnWidth = 320;  // the vault's dashboard column

// The options' pages: unlike a plain QStackedWidget (as tall as its tallest page), only the
// page shown counts for its size, so a short page (PIN) doesn't scroll as far as a long one.
class CurrentPageStack : public QStackedWidget {
public:
    explicit CurrentPageStack(QWidget* parent) : QStackedWidget(parent) {
        connect(this, &QStackedWidget::currentChanged, this, [this] { updateGeometry(); });
    }
    QSize sizeHint() const override { return currentWidget() != nullptr ? currentWidget()->sizeHint() : QSize(); }
    QSize minimumSizeHint() const override {
        return currentWidget() != nullptr ? currentWidget()->minimumSizeHint() : QSize();
    }
    bool hasHeightForWidth() const override { return currentWidget() != nullptr && currentWidget()->hasHeightForWidth(); }
    int heightForWidth(int width) const override {
        return currentWidget() != nullptr ? currentWidget()->heightForWidth(width) : -1;
    }
};

// A scroll area inside a card: as tall as what it holds when there is room, and down to
// `minimum` px (then scrolling) when there isn't. The card's frame and padding always stay.
class FitScroll : public QScrollArea {
public:
    FitScroll(QWidget* content, int minimum, QWidget* parent) : QScrollArea(parent), minimum_(minimum) {
        setObjectName("detailScroll");
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWidget(content);
        content->installEventFilter(this);
    }
    QSize sizeHint() const override {
        const QWidget* content = widget();
        const int width = viewport()->width() > 0 ? viewport()->width() : content->sizeHint().width();
        const int height = content->hasHeightForWidth() ? content->heightForWidth(width) : content->sizeHint().height();
        return {content->sizeHint().width(), height};
    }
    QSize minimumSizeHint() const override { return {0, minimum_}; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == widget() && event->type() == QEvent::LayoutRequest) {
            updateGeometry();  // what it holds changed size: the card follows
            QTimer::singleShot(0, this, [this] { snapToWholeLines(); });
        }
        return QScrollArea::eventFilter(watched, event);
    }
    void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        QTimer::singleShot(0, this, [this] { snapToWholeLines(); });
    }

private:
    // When not everything fits, the visible part ends after the last line that fits completely:
    // a line that would show only its top half waits below (scroll to see it) instead.
    void snapToWholeLines() {
        QWidget* content = widget();
        QLayout* layout = content != nullptr ? content->layout() : nullptr;
        if (layout == nullptr) {
            return;
        }
        layout->activate();
        const int room = height();  // the whole area, before any snapping
        std::vector<QRect> whole;  // the lines that fit completely, top to bottom
        bool cut = false;
        for (int i = 0; i < layout->count(); ++i) {
            QLayoutItem* item = layout->itemAt(i);
            if (item->spacerItem() != nullptr || item->isEmpty()) {
                continue;
            }
            const QRect box = item->geometry();
            if (box.bottom() + 1 <= room) {
                whole.push_back(box);
            } else if (box.top() < room) {
                cut = true;  // this line would be cut through
            }
        }
        while (cut && !whole.empty() && whole.back().height() <= 2) {
            whole.pop_back();  // a divider with nothing under it goes too
        }
        const int lastBottom = whole.empty() ? 0 : whole.back().bottom() + 1;
        const int margin = cut && lastBottom > 0 ? room - lastBottom : 0;
        if (margin != snapMargin_) {
            snapMargin_ = margin;
            setViewportMargins(0, 0, 0, margin);
        }
    }

    int minimum_;
    int snapMargin_ = 0;
};

// The part of a card that scrolls when the window is short: returns its layout. The card's
// heading (added before) and anything added to `cardLayout` after stay in place.
QVBoxLayout* scrollingBody(QFrame* card, QVBoxLayout* cardLayout, int minimum, int spacing, int stretch) {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(spacing);
    auto* scroll = new FitScroll(body, minimum, card);
    roundScrollCorners(scroll, QMargins(0, 0, 0, 0), 10);
    new OverlayScrollBar(scroll, card);
    cardLayout->addWidget(scroll, stretch);
    return layout;
}
constexpr int kMaxSessionCount = 9999;  // This Session counts stop here and show "9999+"

// A card's heading: a sky-blue icon and its title.
QHBoxLayout* cardHeading(const QString& iconName, const QString& title, QWidget* card) {
    auto* icon = new QLabel(card);
    icon->setPixmap(iconPixmap(iconName, QColor(palette::kColorSky), 22));
    auto* text = new QLabel(title, card);
    text->setObjectName("cardTitle");
    auto* row = new QHBoxLayout;
    row->setSpacing(12);
    row->addWidget(icon);
    row->addWidget(text);
    row->addStretch();
    return row;
}

QFrame* divider(QWidget* parent) {
    auto* line = new QFrame(parent);
    line->setObjectName("divider");
    line->setFixedHeight(1);
    return line;
}

QFrame* glassCard(const char* name, QWidget* parent) {
    auto* card = new QFrame(parent);
    card->setObjectName(name);
    makeGlass(card);
    return card;
}

QToolButton* fieldButton(const QString& iconName, const QString& tip, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setObjectName("generatorFieldButton");
    button->setIcon(icon(iconName, QColor(palette::kTextSecondary), 20));
    button->setIconSize(QSize(20, 20));
    button->setFixedSize(40, 40);
    button->setToolTip(tip);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

// Why the options can't make a password, in plain words.
QString problemText(core::GeneratorError error) {
    switch (error) {
    case core::GeneratorError::RequirementsTooLong:
        return Text::tr("too many required characters for this length. Make it longer, or lower a minimum.");
    case core::GeneratorError::RulesTooStrict:
        return Text::tr("the rules are too strict, nothing fits them. Loosen one (a length limit, a \"no repeats\" rule, "
               "or the characters left out).");
    case core::GeneratorError::NoWords:
        return Text::tr("no words have that many letters. Widen the word length.");
    case core::GeneratorError::NoCharacterSet:
        return Text::tr("every character is left out. Allow some more.");
    default:
        return Text::tr("these options don't work together.");
    }
}

QString ageText(std::int64_t seconds) {
    if (seconds < 60) {
        return Text::tr("Just now");
    }
    const std::int64_t minutes = seconds / 60;
    return Text::tr("%n minute(s) ago", nullptr, static_cast<int>(minutes));
}

}  // namespace

// A checkbox drawn like the reference: a rounded box (blue with a white tick when on) and a label,
// with an optional second line (e.g. the characters it excludes).
class CheckRow : public QAbstractButton {
public:
    CheckRow(const QString& text, const QString& hint, QWidget* parent) : QAbstractButton(parent), hint_(hint) {
        setText(text);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);  // a click doesn't leave a focus ring; Tab still reaches it
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        const int lines = hint_.isEmpty() ? 1 : 2;
        const int width = kInset + kBox + kGap + std::max(fm.horizontalAdvance(text()), fm.horizontalAdvance(hint_));
        return {width, std::max(kBox + 2 * kInset, lines * fm.height() + 2)};
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // Inset so the rounded corners and the keyboard focus ring are never cut off.
        const QRectF box(kInset, hint_.isEmpty() ? (height() - kBox) / 2.0 + 1 : kInset, kBox - 2, kBox - 2);
        const bool on = isChecked();
        if (on) {
            p.setPen(Qt::NoPen);
            p.setBrush(isEnabled() ? QColor(palette::kColorPrimary) : QColor(palette::kBgCard));
        } else {
            p.setPen(QPen(underMouse() ? QColor(palette::kColorSky) : QColor(palette::kBorderDefault), 1.5));
            p.setBrush(QColor(palette::kBgSecondary));
        }
        p.drawRoundedRect(box, 6, 6);
        if (on) {
            QPainterPath tick;
            tick.moveTo(box.left() + box.width() * 0.26, box.top() + box.height() * 0.52);
            tick.lineTo(box.left() + box.width() * 0.43, box.top() + box.height() * 0.69);
            tick.lineTo(box.left() + box.width() * 0.75, box.top() + box.height() * 0.33);
            p.setPen(QPen(QColor(palette::kTextOnAccent), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(tick);
        }
        if (hasFocus()) {
            p.setPen(QPen(QColor(palette::kColorCyan), 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box.adjusted(-2, -2, 2, 2), 7, 7);
        }
        const QFontMetrics fm(font());
        const int x = kInset + kBox + kGap;
        p.setPen(isEnabled() || on ? QColor(palette::kTextPrimary) : QColor(palette::kTextDisabled));
        if (hint_.isEmpty()) {
            p.drawText(QRect(x, 0, width() - x, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
        } else {
            p.drawText(QRect(x, 0, width() - x, fm.height()), Qt::AlignVCenter | Qt::AlignLeft, text());
            p.setPen(QColor(palette::kTextSecondary));
            p.drawText(QRect(x, fm.height() + 2, width() - x, fm.height()), Qt::AlignVCenter | Qt::AlignLeft, hint_);
        }
    }
    void enterEvent(QEnterEvent* event) override {
        QAbstractButton::enterEvent(event);
        update();
    }
    void leaveEvent(QEvent* event) override {
        QAbstractButton::leaveEvent(event);
        update();
    }

private:
    static constexpr int kBox = 24;
    static constexpr int kInset = 3;  // px around the box (its focus ring sits 2 px outside it)
    static constexpr int kGap = 14;
    QString hint_;
};

// A preset tile: when chosen it lights up cyan for a moment, then settles to its border (kFast).
// A line edit that cancels on Esc.
class NameEdit : public QLineEdit {
public:
    NameEdit(QWidget* parent, std::function<void()> onEscape) : QLineEdit(parent), onEscape_(std::move(onEscape)) {}

protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape) {
            onEscape_();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }

private:
    std::function<void()> onEscape_;
};

class PresetTile : public QPushButton {
public:
    explicit PresetTile(QWidget* parent) : QPushButton(parent) {
        glow_ = new QVariantAnimation(this);
        glow_->setDuration(motion::kEmphasis);
        glow_->setStartValue(1.0);
        glow_->setEndValue(0.0);
        glow_->setEasingCurve(QEasingCurve::OutCubic);
        connect(glow_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            level_ = value.toReal();
            update();
        });
    }

    void flash() {
        if (!motion::enabled()) {
            return;
        }
        glow_->stop();
        glow_->start();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        if (level_ <= 0) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor fill(palette::kColorCyan);
        fill.setAlphaF(0.22 * level_);
        QColor edge(palette::kColorCyan);
        edge.setAlphaF(level_);
        p.setPen(QPen(edge, 2));
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 12, 12);
    }

private:
    QVariantAnimation* glow_ = nullptr;
    qreal level_ = 0;
};

GeneratorPage::GeneratorPage(QWidget* parent) : QWidget(parent) {
    // The page can hold the keyboard focus itself, for when a box being typed in disappears.
    setFocusPolicy(Qt::ClickFocus);
    optionsCard_ = buildOptionsCard();
    passwordCard_ = buildPasswordCard();
    presetsCard_ = buildPresetsCard();
    analysisCard_ = buildAnalysisCard();
    historyCard_ = buildHistoryCard();
    sessionCard_ = buildSessionCard();

    // The middle column: each card keeps its frame and padding; when the window is short, the
    // inside of each card scrolls (like Generator Options), and the buttons stay in view.
    middleColumn_ = new QWidget(this);
    auto* middle = new QVBoxLayout(middleColumn_);
    middle->setContentsMargins(0, 0, 0, 0);
    middle->setSpacing(16);
    middle->addWidget(passwordCard_, 1);
    middle->addWidget(presetsCard_);
    middleColumn_->installEventFilter(this);

    rightColumn_ = new QWidget(this);
    rightColumn_->setFixedWidth(kRightColumnWidth);
    auto* right = new QVBoxLayout(rightColumn_);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(16);
    right->addWidget(analysisCard_);
    right->addWidget(historyCard_, 1);
    right->addWidget(sessionCard_);
    historyCard_->setMinimumHeight(220);  // room for a row or two; the session card gives way first
    rightColumn_->installEventFilter(this);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    outer->addWidget(buildPickStrip());
    auto* columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(16);
    columns->addWidget(optionsCard_, 5);
    columns->addWidget(middleColumn_, 6);
    columns->addWidget(rightColumn_);
    outer->addLayout(columns, 1);

    // The new password "scrambles" into place: random characters settle left to right
    // (kShowpiece). The random characters are decoration only, never the password.
    scramble_ = new QVariantAnimation(this);
    scramble_->setDuration(motion::kShowpiece);
    scramble_->setStartValue(0.0);
    scramble_->setEndValue(1.0);
    connect(scramble_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        if (!revealed_ || current_.empty()) {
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
        passwordText_->setText(colouredHtml(shown, mode_ != Mode::Passphrase));
    });
    connect(scramble_, &QVariantAnimation::finished, this, &GeneratorPage::showPassword);

    // Recent Generations: each item disappears 5 minutes after it was made.
    historyTimer_ = new QTimer(this);
    historyTimer_->setInterval(5000);
    connect(historyTimer_, &QTimer::timeout, this, [this] {
        history_.expire(QDateTime::currentSecsSinceEpoch());
        refreshHistory();
    });
    historyTimer_->start();

    auto* regenerate = new QShortcut(QKeySequence("Ctrl+R"), this);
    regenerate->setContext(Qt::WidgetWithChildrenShortcut);
    connect(regenerate, &QShortcut::activated, this, [this] { generate(); });
    // Ctrl+C copies the password (a text field with the focus copies its own selection instead:
    // it takes the key first). Ctrl+S starts a new item with it.
    auto* copyKey = new QShortcut(QKeySequence::Copy, this);
    copyKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(copyKey, &QShortcut::activated, this, &GeneratorPage::copyCurrent);
    auto* saveKey = new QShortcut(QKeySequence::Save, this);
    saveKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(saveKey, &QShortcut::activated, this, [this] {
        if (picking_) {
            usePicked();
        } else {
            saveCurrent();
        }
    });

    choosePreset(Preset::Strong);
    refreshHistory();
}

GeneratorPage::~GeneratorPage() {
    wipeCurrent();
}

QFrame* GeneratorPage::buildOptionsCard() {
    QFrame* card = glassCard("generatorCard", this);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(16, 22, 14, 22);  // thinner sides: more room for the options
    layout->setSpacing(18);
    layout->addLayout(cardHeading("settings", Text::tr("Generator Options"), card));

    // Length (characters, words or digits): the number with - and +, then a slider.
    lengthTitle_ = new QLabel(card);
    lengthTitle_->setObjectName("generatorLabel");
    lengthValue_ = new NumberBox(card);
    lengthValue_->setFixedSize(44, 36);
    lengthValue_->onValue = [this](int value) { setLength(value); };
    lessButton_ = new QToolButton(card);
    moreButton_ = new QToolButton(card);
    for (auto [button, name, tip] : {std::tuple{lessButton_, "minus", Text::tr("Shorter")}, std::tuple{moreButton_, "plus", Text::tr("Longer")}}) {
        button->setObjectName("generatorStepButton");
        button->setIcon(icon(name, QColor(palette::kColorSky), 18));
        button->setFixedSize(36, 36);
        button->setToolTip(tip);
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoRepeat(true);
    }
    connect(lessButton_, &QToolButton::clicked, this, [this] { setLength(lengthSlider_->value() - 1); });
    connect(moreButton_, &QToolButton::clicked, this, [this] { setLength(lengthSlider_->value() + 1); });
    auto* lengthRow = new QHBoxLayout;
    lengthRow->setSpacing(6);
    lengthRow->addWidget(lengthTitle_);
    lengthRow->addStretch();
    lengthRow->addWidget(lengthValue_);
    lengthRow->addWidget(lessButton_);
    lengthRow->addWidget(moreButton_);
    layout->addLayout(lengthRow);

    lengthSlider_ = new QSlider(Qt::Horizontal, card);
    lengthSlider_->setObjectName("generatorSlider");
    lengthSlider_->setCursor(Qt::PointingHandCursor);
    connect(lengthSlider_, &QSlider::valueChanged, this, &GeneratorPage::setLength);
    layout->addWidget(lengthSlider_);
    lengthCaption_ = new QLabel(card);
    lengthCaption_->setObjectName("generatorCaption");
    layout->addWidget(lengthCaption_);

    // What the password is made of: one page per mode.
    modeOptions_ = new CurrentPageStack(card);
    const auto noSymbolsOrOff = [this] { return options_.symbols; };

    // --- Strong / Custom: random characters ---
    auto* characters = new QWidget(modeOptions_);
    auto* charLayout = new QVBoxLayout(characters);
    charLayout->setContentsMargins(4, 4, 8, 4);  // room for the boxes' corners and focus ring
    charLayout->setSpacing(16);
    // The last kind still on can't be switched off: there would be nothing to choose from.
    const auto notLastKind = [this](const bool* kind) {
        return [this, kind] {
            const int on = int{options_.uppercase} + int{options_.lowercase} + int{options_.digits} + int{options_.symbols};
            return !(on == 1 && *kind);
        };
    };
    upper_ = addToggle(charLayout, characters, Text::tr("Uppercase Letters (A – Z)"), {}, options_.uppercase, true,
                       notLastKind(&options_.uppercase));
    lower_ = addToggle(charLayout, characters, Text::tr("Lowercase Letters (a – z)"), {}, options_.lowercase, true,
                       notLastKind(&options_.lowercase));
    digits_ = addToggle(charLayout, characters, Text::tr("Numbers (0 – 9)"), {}, options_.digits, true, notLastKind(&options_.digits));
    symbols_ = addToggle(charLayout, characters, "Symbols (! @ # $ % ^ & *)", {}, options_.symbols, true,
                         notLastKind(&options_.symbols));
    addToggle(charLayout, characters, Text::tr("Exclude Similar Characters"), Text::tr("(i, l, I, 1, o, O, 0)"), options_.exclude_similar, true)
        ->setToolTip(Text::tr("Characters that are easy to mix up when you read or type the password by hand"));
    addToggle(charLayout, characters, Text::tr("Avoid Ambiguous Symbols"), "( ( ) [ ] { } / ; : , . ~ )", options_.avoid_ambiguous, true)
        ->setToolTip(Text::tr("Symbols that some websites refuse or that are hard to tell apart"));

    addSection(charLayout, characters, Text::tr("Minimums"));
    addStepper(charLayout, characters, Text::tr("Uppercase Letters"), options_.min_uppercase, 0, core::kMaxMinimum, true,
               [this] { return options_.uppercase; });
    addStepper(charLayout, characters, Text::tr("Lowercase Letters"), options_.min_lowercase, 0, core::kMaxMinimum, true,
               [this] { return options_.lowercase; });
    addStepper(charLayout, characters, Text::tr("Numbers"), options_.min_digits, 0, core::kMaxMinimum, true,
               [this] { return options_.digits; });
    addStepper(charLayout, characters, Text::tr("Symbols"), options_.min_symbols, 0, core::kMaxMinimum, true, noSymbolsOrOff);

    addSection(charLayout, characters, Text::tr("Character Rules"));
    addToggle(charLayout, characters, Text::tr("Start with a Letter"), Text::tr("(some websites require it)"), options_.start_with_letter, true);
    addToggle(charLayout, characters, Text::tr("No Symbol at the Start or End"), {}, options_.no_symbol_at_ends, true);
    auto* excludeLabel = new QLabel(Text::tr("Never Use These Characters"), characters);
    excludeLabel->setObjectName("generatorRule");
    excludeChars_ = new QLineEdit(characters);
    excludeChars_->setObjectName("generatorSymbols");
    excludeChars_->setPlaceholderText(Text::tr("e.g. 0O#"));
    excludeChars_->setMaxLength(40);
    excludeChars_->setValidator(new QRegularExpressionValidator(QRegularExpression("[!-~]*"), excludeChars_));
    excludeChars_->setToolTip(Text::tr("Any letters, numbers or symbols to leave out (no spaces)"));
    charLayout->addWidget(excludeLabel);
    charLayout->addWidget(excludeChars_);
    connect(excludeChars_, &QLineEdit::textEdited, this, [this](const QString& text) {
        options_.exclude_chars = text.toStdString();
        ruleChanged(true);
    });

    addSection(charLayout, characters, Text::tr("Patterns"));
    addToggle(charLayout, characters, Text::tr("No Repeated Characters"), Text::tr("(every character at most once)"),
              options_.no_repeated_characters, true);
    addToggle(charLayout, characters, Text::tr("No Identical Characters in a Row"), Text::tr("(never aa or 11)"), options_.no_identical_neighbours, true);
    addToggle(charLayout, characters, Text::tr("No Sequences"), Text::tr("(abc, 321, qwe)"), options_.no_sequences, true);

    addSection(charLayout, characters, Text::tr("Website Rules"));
    allowedRow_ = new QWidget(characters);
    auto* allowedLabel = new QLabel(Text::tr("Allowed Symbols"), allowedRow_);
    allowedLabel->setObjectName("generatorRule");
    allowedReset_ = new QPushButton(Text::tr("Reset"), allowedRow_);
    allowedReset_->setObjectName("clearHistory");
    allowedReset_->setCursor(Qt::PointingHandCursor);
    allowedReset_->setToolTip(Text::tr("Back to all the usual symbols"));
    allowedSymbols_ = new QLineEdit(allowedRow_);
    allowedSymbols_->setObjectName("generatorSymbols");
    allowedSymbols_->setPlaceholderText(QString::fromLatin1(core::kDefaultSymbols.data(),
                                                            static_cast<qsizetype>(core::kDefaultSymbols.size())));
    allowedSymbols_->setMaxLength(40);
    // Symbols only: printable keyboard symbols, no letters, digits or spaces.
    allowedSymbols_->setValidator(new QRegularExpressionValidator(QRegularExpression(R"([!-/:-@\[-`{-~]*)"), allowedSymbols_));
    allowedSymbols_->setToolTip("Type only the symbols the website accepts, e.g. !@#. Empty = all the usual ones.");
    auto* allowedTop = new QHBoxLayout;
    allowedTop->setSpacing(6);
    allowedTop->addWidget(allowedLabel, 1);
    allowedTop->addWidget(allowedReset_);
    auto* allowedLayout = new QVBoxLayout(allowedRow_);
    allowedLayout->setContentsMargins(0, 0, 0, 0);
    allowedLayout->setSpacing(6);
    allowedLayout->addLayout(allowedTop);
    allowedLayout->addWidget(allowedSymbols_);
    charLayout->addWidget(allowedRow_);
    connect(allowedSymbols_, &QLineEdit::textEdited, this, [this](const QString& text) {
        options_.custom_symbols = text.toStdString();
        ruleChanged(true);
    });
    connect(allowedReset_, &QPushButton::clicked, this, [this] {
        options_.custom_symbols.clear();
        ruleChanged(true);
    });
    charLayout->addStretch();
    modeOptions_->addWidget(characters);

    // --- Memorable: words ---
    auto* words = new QWidget(modeOptions_);
    auto* wordLayout = new QVBoxLayout(words);
    wordLayout->setContentsMargins(4, 4, 8, 4);
    wordLayout->setSpacing(16);
    shapePreview_ = new QLabel(words);
    shapePreview_->setObjectName("shapePreview");
    shapePreview_->setWordWrap(true);
    shapePreview_->setToolTip(Text::tr("The shape your options make (# = a digit, ! = a symbol, ? = a random separator)"));
    wordLayout->addWidget(shapePreview_);

    addChoice(wordLayout, words, Text::tr("Word List"), {Text::tr("Large (7,776 words)"), Text::tr("Short (1,296 words)")},
              [this] { return wordList_; }, [this](int value) { wordList_ = value; });
    addSection(wordLayout, words, Text::tr("Words"));
    addStepper(wordLayout, words, Text::tr("Shortest Word (letters)"), passphrase_.min_word_length, 3, 9, false);
    addStepper(wordLayout, words, Text::tr("Longest Word (letters)"), passphrase_.max_word_length, 3, 9, false);
    addToggle(wordLayout, words, Text::tr("No Repeated Words"), {}, passphrase_.no_repeated_words, false);
    addToggle(wordLayout, words, Text::tr("Each Word Starts with a Different Letter"), {}, passphrase_.unique_first_letters, false);

    addChoice(wordLayout, words, Text::tr("Capitals"),
              {Text::tr("None"), Text::tr("First Letter"), Text::tr("ALL CAPS"), Text::tr("Alternate Words"), Text::tr("One Word"), Text::tr("Random Letters")},
              [this] { return static_cast<int>(passphrase_.capitalization); },
              [this](int value) { passphrase_.capitalization = static_cast<core::Capitalization>(value); });

    const std::vector<std::string> separatorValues = {"-", ".", "_", " ", ""};
    addChoice(wordLayout, words, Text::tr("Separator"), {Text::tr("Hyphen  -"), Text::tr("Dot  ."), Text::tr("Underscore  _"), Text::tr("Space"), Text::tr("None"), Text::tr("Random"), Text::tr("Custom")},
              [this, separatorValues] {
                  if (passphrase_.random_separator) {
                      return 5;
                  }
                  if (customSeparatorChosen_) {
                      return 6;
                  }
                  const auto found = std::find(separatorValues.begin(), separatorValues.end(), passphrase_.separator);
                  return found == separatorValues.end() ? 6 : static_cast<int>(found - separatorValues.begin());
              },
              [this, separatorValues](int value) {
                  passphrase_.random_separator = value == 5;
                  customSeparatorChosen_ = value == 6;
                  if (value < 5) {
                      passphrase_.separator = separatorValues[static_cast<std::size_t>(value)];
                  } else if (value == 6) {
                      passphrase_.separator = customSeparator_->text().toStdString();
                      customSeparator_->setFocus();
                  }
              });
    customSeparator_ = new QLineEdit(words);
    customSeparator_->setObjectName("generatorSymbols");
    customSeparator_->setPlaceholderText(Text::tr("Your separator, e.g. +"));
    customSeparator_->setMaxLength(core::kMaxSeparatorLength);
    customSeparator_->setValidator(new QRegularExpressionValidator(QRegularExpression("[ -~]*"), customSeparator_));
    wordLayout->addWidget(customSeparator_);
    connect(customSeparator_, &QLineEdit::textEdited, this, [this](const QString& text) {
        passphrase_.separator = text.toStdString();
        ruleChanged(false);
    });

    const std::vector<QString> places = {Text::tr("End"), Text::tr("Start"), Text::tr("Between Words"), Text::tr("Attached to a Word"), Text::tr("Spread")};
    addSection(wordLayout, words, Text::tr("Numbers"));
    addStepper(wordLayout, words, Text::tr("Digits"), passphrase_.digits, 0, core::kMaxPassphraseDigits, false);
    addChoice(wordLayout, words, {}, places, [this] { return static_cast<int>(passphrase_.digit_placement); },
              [this](int value) { passphrase_.digit_placement = static_cast<core::Placement>(value); });
    addSection(wordLayout, words, Text::tr("Symbols"));
    addStepper(wordLayout, words, Text::tr("Symbols"), passphrase_.symbols, 0, core::kMaxPassphraseSymbols, false);
    addChoice(wordLayout, words, {}, places, [this] { return static_cast<int>(passphrase_.symbol_placement); },
              [this](int value) { passphrase_.symbol_placement = static_cast<core::Placement>(value); });
    phraseSymbols_ = new QLineEdit(words);
    phraseSymbols_->setObjectName("generatorSymbols");
    phraseSymbols_->setPlaceholderText(QString::fromLatin1(core::kDefaultSymbols.data(),
                                                           static_cast<qsizetype>(core::kDefaultSymbols.size())));
    phraseSymbols_->setMaxLength(40);
    phraseSymbols_->setValidator(new QRegularExpressionValidator(QRegularExpression(R"([!-/:-@\[-`{-~]*)"), phraseSymbols_));
    phraseSymbols_->setToolTip(Text::tr("The symbols it may use (also for a random separator and padding). Empty = all the usual ones."));
    wordLayout->addWidget(phraseSymbols_);
    connect(phraseSymbols_, &QLineEdit::textEdited, this, [this](const QString& text) {
        passphrase_.symbol_set = text.toStdString();
        ruleChanged(false);
    });

    addSection(wordLayout, words, Text::tr("Total Length"));
    addStepper(wordLayout, words, Text::tr("At Least (0 = any)"), passphrase_.min_total_length, 0, core::kMaxPassphraseLength, false);
    addStepper(wordLayout, words, Text::tr("At Most (0 = any)"), passphrase_.max_total_length, 0, core::kMaxPassphraseLength, false);
    addStepper(wordLayout, words, Text::tr("Pad with a Symbol to (0 = off)"), passphrase_.pad_to_length, 0,
               core::kMaxPassphraseLength, false);
    auto* wordNote = new QLabel(Text::tr("Words from the EFF word lists. Each word adds about 13 bits of strength "
                                "(about 10 with the Short list)."), words);
    wordNote->setObjectName("generatorCaption");
    wordNote->setWordWrap(true);
    wordLayout->addWidget(wordNote);
    wordLayout->addStretch();
    modeOptions_->addWidget(words);

    // --- PIN ---
    auto* pin = new QWidget(modeOptions_);
    auto* pinLayout = new QVBoxLayout(pin);
    pinLayout->setContentsMargins(4, 4, 8, 4);
    pinLayout->setSpacing(16);
    auto* pinNote = new QLabel(Text::tr("Numbers only, for bank cards, phones and door codes. PINs are short, so they are "
                               "weak on their own: use them only where a PIN is asked for."), pin);
    pinNote->setObjectName("generatorCaption");
    pinNote->setWordWrap(true);
    pinLayout->addWidget(pinNote);
    addToggle(pinLayout, pin, Text::tr("No Digit Twice in a Row"), Text::tr("(never 11)"), pin_.no_repeats_in_a_row, false);
    addToggle(pinLayout, pin, Text::tr("No Easy Patterns"), "(1234, 4321, 1111, 1212)", pin_.no_patterns, false);
    pinLayout->addStretch();
    modeOptions_->addWidget(pin);

    // The options scroll inside the card when the window is short.
    auto* scroll = new QScrollArea(card);
    scroll->setObjectName("detailScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    roundScrollCorners(scroll, QMargins(0, 0, 0, 0), 10);
    scroll->setWidget(modeOptions_);
    layout->addWidget(scroll, 1);
    return card;
}

QLabel* GeneratorPage::addSection(QVBoxLayout* layout, QWidget* parent, const QString& title, bool line) {
    if (line) {
        layout->addWidget(divider(parent));
    }
    auto* label = new QLabel(title, parent);
    label->setObjectName("generatorLabel");
    layout->addWidget(label);
    return label;
}

void GeneratorPage::addStepper(QVBoxLayout* layout, QWidget* parent, const QString& name, int& target, int low, int high,
                               bool customRule, std::function<bool()> enabled) {
    Stepper stepper;
    stepper.target = &target;
    stepper.low = low;
    stepper.high = high;
    stepper.enabled = std::move(enabled);
    stepper.row = new QWidget(parent);
    auto* label = new QLabel(name, stepper.row);
    label->setObjectName("generatorRule");
    stepper.value = new NumberBox(stepper.row);
    stepper.value->setFixedSize(44, 30);
    stepper.value->setRange(low, high);
    stepper.less = new QToolButton(stepper.row);
    stepper.more = new QToolButton(stepper.row);
    for (auto [button, iconName] : {std::pair{stepper.less, "minus"}, std::pair{stepper.more, "plus"}}) {
        button->setObjectName("generatorStepButton");
        button->setIcon(icon(iconName, QColor(palette::kColorSky), 16));
        button->setFixedSize(30, 30);
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoRepeat(true);
    }
    auto* row = new QHBoxLayout(stepper.row);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    row->addWidget(label, 1);
    row->addWidget(stepper.value);
    row->addWidget(stepper.less);
    row->addWidget(stepper.more);
    layout->addWidget(stepper.row);

    int* value = &target;
    auto set = [this, value, low, high, customRule](int number) {
        number = std::clamp(number, low, high);
        if (*value != number) {
            *value = number;
            ruleChanged(customRule);
        }
    };
    stepper.value->onValue = set;
    connect(stepper.less, &QToolButton::clicked, this, [value, set] { set(*value - 1); });
    connect(stepper.more, &QToolButton::clicked, this, [value, set] { set(*value + 1); });
    steppers_.push_back(std::move(stepper));
}

CheckRow* GeneratorPage::addToggle(QVBoxLayout* layout, QWidget* parent, const QString& text, const QString& hint,
                                   bool& target, bool customRule, std::function<bool()> enabled) {
    auto* row = new CheckRow(text, hint, parent);
    layout->addWidget(row);
    bool* value = &target;
    connect(row, &QAbstractButton::toggled, this, [this, value, customRule](bool on) {
        if (!syncing_ && *value != on) {
            *value = on;
            ruleChanged(customRule);
        }
    });
    toggles_.push_back({row, value, std::move(enabled)});
    return row;
}

QButtonGroup* GeneratorPage::addChoice(QVBoxLayout* layout, QWidget* parent, const QString& title,
                                       const std::vector<QString>& names, std::function<int()> get,
                                       std::function<void(int)> set) {
    if (!title.isEmpty()) {
        addSection(layout, parent, title);
    }
    auto* pills = new FlowBox(parent, 8);
    auto* group = new QButtonGroup(this);
    for (std::size_t i = 0; i < names.size(); ++i) {
        auto* pill = new QPushButton(names[i]);
        pill->setObjectName("optionPill");
        pill->setCheckable(true);
        pill->setFixedHeight(28);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setFocusPolicy(Qt::TabFocus);
        group->addButton(pill, static_cast<int>(i));
        pills->add(pill);
    }
    layout->addWidget(pills);
    connect(group, &QButtonGroup::idClicked, this, [this, set](int id) {
        set(id);
        ruleChanged(false);
    });
    choices_.push_back({group, std::move(get)});
    return group;
}

QFrame* GeneratorPage::buildPasswordCard() {
    QFrame* card = glassCard("generatorCard", this);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(22, 22, 22, 22);
    layout->setSpacing(16);
    layout->addLayout(cardHeading("key", Text::tr("Generated Password"), card));
    QVBoxLayout* cardLayout = layout;
    layout = scrollingBody(card, cardLayout, 92, 16, 1);  // the password, strength and checks scroll when short
                                                          // (at least the password stays in view)

    // The password, with hide/show, copy and regenerate inside the field.
    auto* field = new QFrame(card);
    field->setObjectName("generatedField");
    passwordText_ = new QLabel(field);
    passwordText_->setObjectName("generatedPassword");
    passwordText_->setTextFormat(Qt::RichText);
    passwordText_->setWordWrap(true);
    passwordText_->setMinimumWidth(80);
    revealButton_ = fieldButton("eye-off", Text::tr("Hide the password"), field);
    auto* copy = fieldButton("copy", Text::tr("Copy (it clears from the clipboard after a while)"), field);
    auto* again = fieldButton("refresh-cw", Text::tr("Generate another (Ctrl+R)"), field);
    connect(revealButton_, &QToolButton::clicked, this, [this] {
        revealed_ = !revealed_;
        revealButton_->setIcon(icon(revealed_ ? "eye-off" : "eye", QColor(palette::kTextSecondary), 20));
        revealButton_->setToolTip(revealed_ ? Text::tr("Hide the password") : Text::tr("Show the password"));
        scramble_->stop();
        showPassword();
    });
    connect(copy, &QToolButton::clicked, this, &GeneratorPage::copyCurrent);
    connect(again, &QToolButton::clicked, this, [this] { generate(); });
    auto* fieldLayout = new QHBoxLayout(field);
    fieldLayout->setContentsMargins(18, 10, 10, 10);
    fieldLayout->setSpacing(4);
    fieldLayout->addWidget(passwordText_, 1);
    fieldLayout->addWidget(revealButton_, 0, Qt::AlignVCenter);
    fieldLayout->addWidget(copy, 0, Qt::AlignVCenter);
    fieldLayout->addWidget(again, 0, Qt::AlignVCenter);
    layout->addWidget(field);
    staleNote_ = new QLabel(card);
    staleNote_->setObjectName("fieldNote");
    staleNote_->setWordWrap(true);
    layout->addWidget(staleNote_);
    layout->addWidget(divider(card));

    // Strength: label and verdict, the five-segment bar, then the checklist.
    auto* strengthLabel = new QLabel(Text::tr("Password Strength"), card);
    strengthLabel->setObjectName("generatorLabel");
    strengthIcon_ = new QLabel(card);
    strengthText_ = new QLabel(card);
    strengthText_->setObjectName("generatorVerdict");
    auto* strengthRow = new QHBoxLayout;
    strengthRow->setSpacing(8);
    strengthRow->addWidget(strengthLabel);
    strengthRow->addStretch();
    strengthRow->addWidget(strengthIcon_);
    strengthRow->addWidget(strengthText_);
    layout->addLayout(strengthRow);
    strengthBar_ = new StrengthBar(card);
    layout->addWidget(strengthBar_);

    auto* rules = new QGridLayout;
    rulesGrid_ = rules;
    rules->setHorizontalSpacing(24);
    rules->setVerticalSpacing(12);
    const QString ruleTexts[] = {Text::tr("At least 12 characters"), Text::tr("Includes lowercase letters"), Text::tr("Includes uppercase letters"),
                               Text::tr("Includes numbers and symbols")};
    for (int i = 0; i < 4; ++i) {
        auto* ruleIcon = new QLabel(card);
        auto* ruleText = new QLabel(ruleTexts[i], card);
        ruleText->setObjectName("generatorRule");
        auto* rule = new QHBoxLayout;
        rule->setSpacing(10);
        rule->addWidget(ruleIcon);
        rule->addWidget(ruleText, 1);
        rules->addLayout(rule, i / 2, i % 2);
        ruleRows_.push_back(rule);
        ruleIcons_.push_back(ruleIcon);
    }
    layout->addLayout(rules);
    // What the colours in the password mean (digits and symbols are coloured).
    auto* key = new QLabel(card);
    key->setObjectName("generatorCaption");
    key->setWordWrap(true);
    key->setTextFormat(Qt::RichText);
    key->setText(QString(Text::tr("Colours in the password: <span style=\"color:%1\">Aa</span> letters \u00b7 "
                         "<span style=\"color:%2\">123</span> numbers \u00b7 <span style=\"color:%3\">#$%</span> symbols"))
                     .arg(palette::kTextPrimary, palette::kColorSky, palette::kColorCyan));
    key->setToolTip(Text::tr("Coloured so look-alike characters are easier to tell apart when you type the password by hand."));
    layout->addWidget(key);
    layout->addStretch(1);
    layout = cardLayout;  // the buttons stay in view below the scrolling part
    layout->addWidget(divider(card));

    // Generate | Copy | Save to Vault
    auto* generateButton = new QPushButton(Text::tr("Generate Password"), card);
    generateButton_ = generateButton;
    generateButton->setObjectName("primaryButton");
    generateButton->setIcon(icon("zap", QColor(palette::kTextOnAccent), 20));
    auto* copyButton = new QPushButton(Text::tr("Copy"), card);
    copyButton_ = copyButton;
    copyButton->setIcon(icon("copy", QColor(palette::kTextPrimary), 20));
    // Save to Vault ▾: the icon, text and chevron are laid out inside the button (a menu opens).
    auto* saveButton = new QPushButton(card);
    saveButton_ = saveButton;
    saveButton->setAccessibleName(Text::tr("Save to Vault"));
    saveButton->setToolTip(Text::tr("A new credential with this password (Ctrl+S), or put it into a credential you have"));
    auto* saveIcon = new QLabel(saveButton);
    saveIcon->setPixmap(iconPixmap("bookmark", QColor(palette::kTextPrimary), 20));
    auto* saveText = new QLabel(Text::tr("Save to Vault"), saveButton);
    saveText->setObjectName("buttonText");
    auto* chevron = new QLabel(saveButton);
    chevron->setPixmap(iconPixmap("chevron-down", QColor(palette::kTextSecondary), 16));
    for (QLabel* label : {saveIcon, saveText, chevron}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    saveIcon_ = saveIcon;
    saveText_ = saveText;
    saveChevron_ = chevron;
    auto* saveInner = new QHBoxLayout(saveButton);
    saveInner->setContentsMargins(12, 0, 12, 0);
    saveInner->setSpacing(6);
    saveInner->addStretch();
    saveInner->addWidget(saveIcon);
    saveInner->addWidget(saveText);
    saveInner->addSpacing(2);
    saveInner->addWidget(chevron);
    saveInner->addStretch();
    auto* buttons = new QGridLayout;
    buttonsGrid_ = buttons;
    buttons->setHorizontalSpacing(10);
    buttons->setVerticalSpacing(12);
    for (QPushButton* button : {generateButton, copyButton, saveButton}) {
        button->setProperty("large", true);
        button->setMinimumHeight(52);
        button->setIconSize(QSize(20, 20));
        button->setCursor(Qt::PointingHandCursor);
    }
    saveButton->setMinimumWidth(saveButton->layout()->sizeHint().width() + 8);  // never cuts "Save to Vault"
    layout->addLayout(buttons);
    compact_ = true;          // so the first fit places everything
    fitMiddleToWidth(10000);  // wide until the column's real width is known
    connect(generateButton, &QPushButton::clicked, this, [this] { generate(); });
    connect(copyButton, &QPushButton::clicked, this, &GeneratorPage::copyCurrent);
    connect(saveButton, &QPushButton::clicked, this, [this] {
        if (picking_) {
            usePicked();
        } else {
            showSaveMenu();
        }
    });
    return card;
}

QWidget* GeneratorPage::buildPickStrip() {
    pickHolder_ = new QWidget(this);
    auto* holderLayout = new QVBoxLayout(pickHolder_);
    holderLayout->setContentsMargins(0, 0, 0, 16);  // the gap above the cards
    auto* strip = new QFrame(pickHolder_);
    strip->setObjectName("pickStrip");
    auto* stripIcon = new QLabel(strip);
    stripIcon->setPixmap(iconPixmap("key-round", QColor(palette::kColorSky), 20));
    pickText_ = new QLabel(strip);
    pickText_->setObjectName("pickText");
    pickText_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* back = new QPushButton(Text::tr("Back"), strip);
    back->setIcon(icon("chevron-left", QColor(palette::kTextPrimary), 16));
    back->setCursor(Qt::PointingHandCursor);
    back->setAutoDefault(false);
    back->setToolTip(Text::tr("Back to the credential without a new password"));
    connect(back, &QPushButton::clicked, this, [this] { emit pickCancelled(); });
    auto* use = new QPushButton(Text::tr("Use Password"), strip);
    use->setObjectName("primaryButton");
    use->setIcon(icon("check", QColor(palette::kTextOnAccent), 16));
    use->setCursor(Qt::PointingHandCursor);
    use->setAutoDefault(false);
    use->setToolTip(Text::tr("Put the generated password into the credential (Ctrl+S)"));
    connect(use, &QPushButton::clicked, this, &GeneratorPage::usePicked);
    auto* layout = new QHBoxLayout(strip);
    layout->setContentsMargins(16, 10, 10, 10);
    layout->setSpacing(10);
    layout->addWidget(stripIcon);
    layout->addWidget(pickText_, 1);
    layout->addWidget(back);
    layout->addWidget(use);
    holderLayout->addWidget(strip);

    // Slides open (and shut) by growing its height (kNormal).
    pickSlide_ = new QVariantAnimation(this);
    pickSlide_->setDuration(motion::kNormal);
    pickSlide_->setEasingCurve(motion::easing());
    connect(pickSlide_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& value) { pickHolder_->setMaximumHeight(value.toInt()); });
    connect(pickSlide_, &QVariantAnimation::finished, this, [this] {
        if (!picking_) {
            pickHolder_->hide();
        } else {
            pickHolder_->setMaximumHeight(QWIDGETSIZE_MAX);
        }
    });
    pickHolder_->hide();
    return pickHolder_;
}

void GeneratorPage::startPicking(const QString& title) {
    picking_ = true;
    pickTitle_ = title;
    const QString name = title.isEmpty() ? QString(Text::tr("the new credential"))
                                         : Text::tr("\u201C%1\u201D").arg(title);
    pickText_->setText(QString(Text::tr("Making a password for %1 (not saved yet)")).arg(name));
    setSaveButtonForPicking(true);
    pickSlide_->stop();
    pickHolder_->show();
    const int full = pickHolder_->sizeHint().height();
    if (motion::enabled()) {
        pickHolder_->setMaximumHeight(0);
        pickSlide_->setStartValue(0);
        pickSlide_->setEndValue(full);
        pickSlide_->start();
    } else {
        pickHolder_->setMaximumHeight(QWIDGETSIZE_MAX);
    }
}

void GeneratorPage::stopPicking() {
    if (!picking_) {
        return;
    }
    picking_ = false;
    pickTitle_.clear();
    setSaveButtonForPicking(false);
    pickSlide_->stop();
    if (motion::enabled() && isVisible()) {
        pickSlide_->setStartValue(pickHolder_->height());
        pickSlide_->setEndValue(0);
        pickSlide_->start();
    } else {
        pickHolder_->hide();
    }
}

void GeneratorPage::setSaveButtonForPicking(bool picking) {
    saveIcon_->setPixmap(iconPixmap(picking ? "check" : "bookmark", QColor(palette::kTextPrimary), 20));
    saveText_->setText(picking ? Text::tr("Use Password") : Text::tr("Save to Vault"));
    saveChevron_->setVisible(!picking);
    saveButton_->setAccessibleName(saveText_->text());
    saveButton_->setToolTip(picking ? Text::tr("Put this password into the credential you're editing (Ctrl+S)")
                                    : Text::tr("A new credential with this password (Ctrl+S), or put it into a credential you have"));
    saveButton_->setMinimumWidth(saveButton_->layout()->sizeHint().width() + 8);
    fitMiddleToWidth(middleColumn_->width(), true);
}

void GeneratorPage::usePicked() {
    if (!picking_ || current_.empty()) {
        return;
    }
    handOverBefore_ = actionOfCurrent();
    handOverId_ = remember(pickTitle_.isEmpty()
                               ? QString(Text::tr("In a new credential, not saved yet"))
                               : Text::tr("In \u201C%1\u201D, not saved yet").arg(pickTitle_));
    emit pickUsed(QString::fromStdString(current_));
}

std::vector<SavedRules> GeneratorPage::savedRules() const {
    std::vector<SavedRules> rules;
    for (const SavedPreset& preset : saved_) {
        SavedRules rule;
        rule.name = preset.name;
        rule.kind = preset.mode == Mode::Passphrase ? SavedRules::Kind::Words
                    : preset.mode == Mode::Pin      ? SavedRules::Kind::Pin
                                                    : SavedRules::Kind::Characters;
        rule.options = preset.options;
        rule.passphrase = preset.passphrase;
        rule.pin = preset.pin;
        rule.wordList = preset.wordList;
        rules.push_back(std::move(rule));
    }
    return rules;
}

void GeneratorPage::setSavedRules(const std::vector<SavedRules>& rules) {
    static const std::vector<std::string> standardSeparators = {"-", ".", "_", " ", ""};
    saved_.clear();
    for (const SavedRules& rule : rules) {
        if (static_cast<int>(saved_.size()) >= kMaxSavedPresets) {
            break;
        }
        SavedPreset preset;
        preset.name = rule.name.left(kMaxPresetName);
        preset.mode = rule.kind == SavedRules::Kind::Words ? Mode::Passphrase
                      : rule.kind == SavedRules::Kind::Pin ? Mode::Pin
                                                           : Mode::Password;
        preset.options = rule.options;
        preset.passphrase = rule.passphrase;
        preset.pin = rule.pin;
        preset.wordList = rule.wordList;
        preset.customSeparator = !rule.passphrase.random_separator
                                 && std::find(standardSeparators.begin(), standardSeparators.end(),
                                              rule.passphrase.separator) == standardSeparators.end();
        saved_.push_back(std::move(preset));
    }
    savedActive_ = -1;
    cancelNaming();
    rebuildSaved();
}

void GeneratorPage::showModePage() {
    modeOptions_->setCurrentIndex(static_cast<int>(mode_));  // the stack then measures only this page
}

void GeneratorPage::fitMiddleToWidth(int width, bool force) {
    // Room for the buttons on one line: their smallest widths, the gaps, and the card's padding.
    const int oneLine = generateButton_->minimumSizeHint().width() + copyButton_->minimumSizeHint().width() +
                        saveButton_->minimumWidth() + 2 * 10 + 2 * 22;
    const bool compact = width < oneLine;
    if (compact == compact_ && !force) {
        return;
    }
    compact_ = compact;
    for (QWidget* button : {static_cast<QWidget*>(generateButton_), static_cast<QWidget*>(copyButton_),
                            static_cast<QWidget*>(saveButton_)}) {
        buttonsGrid_->removeWidget(button);
    }
    for (int column = 0; column < 3; ++column) {
        buttonsGrid_->setColumnStretch(column, 0);
    }
    if (compact) {  // Generate on its own line, Copy | Save to Vault below it
        buttonsGrid_->addWidget(generateButton_, 0, 0, 1, 2);
        buttonsGrid_->addWidget(copyButton_, 1, 0);
        buttonsGrid_->addWidget(saveButton_, 1, 1);
        buttonsGrid_->setColumnStretch(0, 2);
        buttonsGrid_->setColumnStretch(1, 3);
    } else {
        buttonsGrid_->addWidget(generateButton_, 0, 0);
        buttonsGrid_->addWidget(copyButton_, 0, 1);
        buttonsGrid_->addWidget(saveButton_, 0, 2);
        buttonsGrid_->setColumnStretch(0, 4);
        buttonsGrid_->setColumnStretch(1, 2);
        buttonsGrid_->setColumnStretch(2, 3);
    }
    // The four strength checks: two columns, or one under the other when narrow.
    for (QLayout* rule : ruleRows_) {
        rulesGrid_->removeItem(rule);
    }
    for (std::size_t i = 0; i < ruleRows_.size(); ++i) {
        const int n = static_cast<int>(i);
        if (compact) {
            rulesGrid_->addLayout(ruleRows_[i], n, 0);
        } else {
            rulesGrid_->addLayout(ruleRows_[i], n / 2, n % 2);
        }
    }
}

void GeneratorPage::keepFocusHere(QWidget* going) {
    // A widget that hides while it has the keyboard focus hands it to the "next" widget, which
    // is the search box at the top. Keep it on this page instead.
    QWidget* focused = QApplication::focusWidget();
    if (going != nullptr && focused != nullptr && (focused == going || going->isAncestorOf(focused))) {
        setFocus(Qt::OtherFocusReason);
    }
}

bool GeneratorPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == rightColumn_ && event->type() == QEvent::Resize) {
        fitRightColumn();
    }
    if (watched == middleColumn_ && event->type() == QEvent::Resize) {
        fitMiddleToWidth(middleColumn_->width());
        // Too short for both middle cards (a small window, or the "for this credential" strip
        // taking room): the presets give way, so the password card keeps its password and buttons.
        const int needed = passwordCard_->minimumSizeHint().height() + 16 + presetsCard_->minimumSizeHint().height();
        presetsCard_->setVisible(middleColumn_->height() >= needed);
    }
    return QWidget::eventFilter(watched, event);
}

QFrame* GeneratorPage::buildPresetsCard() {
    QFrame* card = glassCard("generatorCard", this);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(22, 20, 22, 20);
    layout->setSpacing(16);
    QHBoxLayout* heading = cardHeading("layers", Text::tr("Generation Presets"), card);
    saveRulesButton_ = new QPushButton(Text::tr("Save Rules"), card);
    saveRulesButton_->setObjectName("clearHistory");
    saveRulesButton_->setIcon(icon("plus", QColor(palette::kColorSky), 16));
    saveRulesButton_->setCursor(Qt::PointingHandCursor);
    saveRulesButton_->setToolTip(Text::tr("Keep the current options as your own preset (rules only, never a password)"));
    heading->addWidget(saveRulesButton_);
    layout->addLayout(heading);
    connect(saveRulesButton_, &QPushButton::clicked, this, [this] { startNaming(-1); });
    layout = scrollingBody(card, layout, 28, 16, 0);  // the tiles and saved presets scroll when short (they give way first)
    presets_ = new QButtonGroup(this);
    auto* tiles = new QHBoxLayout;
    tiles->setSpacing(12);
    struct Tile {
        Preset preset;
        const char* icon;
        QString name;
        QString line;
    };
    for (const Tile& tile : {Tile{Preset::Strong, "shield-check", Text::tr("Strong"), Text::tr("Balanced & secure")},
                             Tile{Preset::Memorable, "brain", Text::tr("Memorable"), Text::tr("Easier to remember")},
                             Tile{Preset::Pin, "grip", Text::tr("PIN"), Text::tr("Numbers only")},
                             Tile{Preset::Custom, "sliders-horizontal", Text::tr("Custom"), Text::tr("Your own rules")}}) {
        auto* button = new PresetTile(card);
        button->setObjectName("presetTile");
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumHeight(100);
        auto* iconLabel = new QLabel(button);
        iconLabel->setPixmap(iconPixmap(tile.icon, QColor(palette::kColorSky), 28));
        iconLabel->setAlignment(Qt::AlignCenter);
        auto* name = new QLabel(tile.name, button);
        name->setObjectName("presetName");
        name->setAlignment(Qt::AlignCenter);
        auto* line = new QLabel(tile.line, button);
        line->setObjectName("presetLine");
        line->setAlignment(Qt::AlignCenter);
        line->setWordWrap(true);
        for (QLabel* label : {iconLabel, name, line}) {
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        auto* inner = new QVBoxLayout(button);
        inner->setContentsMargins(6, 12, 6, 12);
        inner->setSpacing(4);
        inner->addWidget(iconLabel);
        inner->addWidget(name);
        inner->addWidget(line);
        presets_->addButton(button, static_cast<int>(tile.preset));
        tiles->addWidget(button, 1);
    }
    connect(presets_, &QButtonGroup::idClicked, this, [this](int id) {
        static_cast<PresetTile*>(presets_->button(id))->flash();
        choosePreset(static_cast<Preset>(id));
    });
    layout->addLayout(tiles);

    // Your saved presets, and the box that names one.
    nameRow_ = new QWidget(card);
    presetName_ = new NameEdit(nameRow_, [this] { cancelNaming(); });
    presetName_->setObjectName("generatorSymbols");
    presetName_->setMaxLength(kMaxPresetName);
    auto* nameSave = new QPushButton(Text::tr("Save"), nameRow_);
    nameSave->setObjectName("primaryButton");
    auto* nameCancel = new QPushButton(Text::tr("Cancel"), nameRow_);
    nameCancel->setObjectName("clearHistory");
    for (QPushButton* button : {nameSave, nameCancel}) {
        button->setCursor(Qt::PointingHandCursor);
        button->setFixedHeight(34);
    }
    auto* nameLayout = new QHBoxLayout(nameRow_);
    nameLayout->setContentsMargins(0, 0, 0, 0);
    nameLayout->setSpacing(8);
    nameLayout->addWidget(presetName_, 1);
    nameLayout->addWidget(nameSave);
    nameLayout->addWidget(nameCancel);
    nameRow_->hide();
    presetNote_ = new QLabel(card);
    presetNote_->setObjectName("fieldNote");
    presetNote_->hide();
    connect(presetName_, &QLineEdit::returnPressed, this, [this] { finishNaming(); });
    connect(nameSave, &QPushButton::clicked, this, [this] { finishNaming(); });
    connect(nameCancel, &QPushButton::clicked, this, [this] { cancelNaming(); });
    savedRow_ = new FlowBox(card, 8);
    savedEmpty_ = new QLabel(Text::tr("Your own presets appear here. Set the options, then press Save Rules."), card);
    savedEmpty_->setObjectName("generatorCaption");
    savedEmpty_->setWordWrap(true);
    layout->addWidget(nameRow_);
    layout->addWidget(presetNote_);
    layout->addWidget(savedRow_);
    layout->addWidget(savedEmpty_);
    rebuildSaved();
    return card;
}

void GeneratorPage::startNaming(int index) {
    renaming_ = index;
    presetName_->setText(index >= 0 ? saved_[static_cast<std::size_t>(index)].name : QString());
    presetName_->setPlaceholderText(index >= 0 ? Text::tr("New name") : Text::tr("Name, e.g. My Bank"));
    presetNote_->setText(index >= 0 ? QString(Text::tr("Rename \"%1\"")).arg(saved_[static_cast<std::size_t>(index)].name)
                                    : QString(Text::tr("Name your preset. It keeps the options shown now.")));
    presetNote_->setProperty("warning", false);
    presetNote_->style()->unpolish(presetNote_);
    presetNote_->style()->polish(presetNote_);
    nameRow_->show();
    presetNote_->show();
    presetName_->setFocus();
    presetName_->selectAll();
}

void GeneratorPage::cancelNaming() {
    keepFocusHere(nameRow_);
    renaming_ = -1;
    presetName_->clear();
    nameRow_->hide();
    presetNote_->hide();
}

void GeneratorPage::finishNaming() {
    QString name = presetName_->text().simplified();
    if (!name.isEmpty()) {
        name[0] = name[0].toUpper();  // like categories: starts with a capital
    }
    QString problem;
    if (name.isEmpty()) {
        problem = Text::tr("Type a name first.");
    } else if (!name.contains(QRegularExpression("[\\p{L}\\p{N}]"))) {
        problem = Text::tr("Use at least one letter or number.");
    }
    for (std::size_t i = 0; i < saved_.size() && problem.isEmpty(); ++i) {
        if (static_cast<int>(i) != renaming_ && saved_[i].name.compare(name, Qt::CaseInsensitive) == 0) {
            problem = QString(Text::tr("You already have a preset called \"%1\".")).arg(saved_[i].name);
        }
    }
    if (!problem.isEmpty()) {
        presetNote_->setText(problem);
        presetNote_->setProperty("warning", true);
        presetNote_->style()->unpolish(presetNote_);
        presetNote_->style()->polish(presetNote_);
        presetName_->setFocus();
        return;
    }
    int appeared = -1;
    if (renaming_ >= 0) {
        saved_[static_cast<std::size_t>(renaming_)].name = name;
    } else {
        SavedPreset preset;
        preset.name = name;
        preset.mode = mode_;
        preset.options = options_;
        preset.passphrase = passphrase_;
        preset.pin = pin_;
        preset.wordList = wordList_;
        preset.customSeparator = customSeparatorChosen_;
        saved_.push_back(std::move(preset));
        appeared = static_cast<int>(saved_.size()) - 1;
        savedActive_ = appeared;
    }
    cancelNaming();
    rebuildSaved(appeared);
    emit savedRulesChanged();
}

void GeneratorPage::applySaved(int index) {
    const SavedPreset& preset = saved_[static_cast<std::size_t>(index)];
    mode_ = preset.mode;
    options_ = preset.options;
    passphrase_ = preset.passphrase;
    pin_ = preset.pin;
    wordList_ = preset.wordList;
    customSeparatorChosen_ = preset.customSeparator;
    preset_ = mode_ == Mode::Passphrase ? Preset::Memorable : mode_ == Mode::Pin ? Preset::Pin : Preset::Custom;
    presets_->button(static_cast<int>(preset_))->setChecked(true);
    showModePage();
    savedActive_ = index;
    syncControls();
    optionsTouched();
    rebuildSaved();
}

void GeneratorPage::deleteSaved(int index) {
    QWidget* chip = savedRow_->findChild<QWidget*>(QString("savedPreset%1").arg(index));
    auto remove = [this, index] {
        saved_.erase(saved_.begin() + index);
        if (savedActive_ == index) {
            savedActive_ = -1;
        } else if (savedActive_ > index) {
            --savedActive_;
        }
        cancelNaming();
        rebuildSaved();
        emit savedRulesChanged();
    };
    if (chip == nullptr || !motion::enabled()) {
        remove();
        return;
    }
    auto* effect = new QGraphicsOpacityEffect(chip);
    chip->setGraphicsEffect(effect);
    auto* fade = new QPropertyAnimation(effect, "opacity", chip);
    fade->setDuration(motion::kNormal);
    fade->setStartValue(1.0);
    fade->setEndValue(0.0);
    fade->setEasingCurve(motion::easing());
    chip->setEnabled(false);
    connect(fade, &QPropertyAnimation::finished, this, remove);
    fade->start();
}

void GeneratorPage::rebuildSaved(int appeared) {
    savedRow_->clear();
    for (std::size_t i = 0; i < saved_.size(); ++i) {
        const int index = static_cast<int>(i);
        auto* chip = new QFrame;
        chip->setObjectName(QString("savedPreset%1").arg(index));
        auto* name = new QPushButton(saved_[i].name, chip);
        name->setObjectName("optionPill");
        name->setCheckable(true);
        name->setChecked(index == savedActive_);
        name->setFixedHeight(28);
        name->setCursor(Qt::PointingHandCursor);
        name->setFocusPolicy(Qt::TabFocus);
        const QString kinds[] = {Text::tr("Random characters"), Text::tr("Words"), Text::tr("PIN")};
        name->setToolTip(QString(Text::tr("%1 · click to use these rules")).arg(kinds[static_cast<int>(saved_[i].mode)]));
        auto* more = new QToolButton(chip);
        more->setObjectName("rowMenuButton");
        more->setIcon(icon("ellipsis", QColor(palette::kColorSky), 16));
        more->setFixedSize(26, 26);
        more->setCursor(Qt::PointingHandCursor);
        more->setToolTip(Text::tr("Rename or delete"));
        auto* row = new QHBoxLayout(chip);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(8);
        row->addWidget(name);
        row->addWidget(more);
        connect(name, &QPushButton::clicked, this, [this, index] { applySaved(index); });
        connect(more, &QToolButton::clicked, this, [this, index, more] {
            QMenu menu(more);
            menu.addAction(icon("pencil", QColor(palette::kColorSky), 16), Text::tr("Rename"), this, [this, index] { startNaming(index); });
            menu.addAction(icon("trash", QColor(palette::kDanger), 16), Text::tr("Delete"), this, [this, index] { deleteSaved(index); });
            menu.exec(more->mapToGlobal(QPoint(0, more->height() + 4)));
        });
        savedRow_->add(chip);
        chip->show();  // added to a row that may already be on screen
        if (index == appeared && motion::enabled()) {  // a new preset fades in, then glows once
            auto* effect = new QGraphicsOpacityEffect(chip);
            chip->setGraphicsEffect(effect);
            auto* fade = new QPropertyAnimation(effect, "opacity", chip);
            fade->setDuration(motion::kEmphasis);
            fade->setStartValue(0.0);
            fade->setEndValue(1.0);
            fade->setEasingCurve(motion::easing());
            connect(fade, &QPropertyAnimation::finished, chip, [chip] { chip->setGraphicsEffect(nullptr); });
            fade->start(QAbstractAnimation::DeleteWhenStopped);
        }
    }
    savedEmpty_->setVisible(saved_.empty());
    savedRow_->setVisible(!saved_.empty());
    const bool full = static_cast<int>(saved_.size()) >= kMaxSavedPresets;
    saveRulesButton_->setEnabled(!full);
    saveRulesButton_->setToolTip(full ? QString(Text::tr("You can keep up to %1 presets. Delete one to save another.")).arg(kMaxSavedPresets)
                                      : QString(Text::tr("Keep the current options as your own preset (rules only, never a password)")));
}

QFrame* GeneratorPage::buildAnalysisCard() {
    QFrame* card = glassCard("generatorCard", this);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(14);
    layout->addLayout(cardHeading("chart-column-big", Text::tr("Password Analysis"), card));
    layout->addWidget(divider(card));
    const QString names[] = {Text::tr("Length"), Text::tr("Character Types"), Text::tr("Entropy"), Text::tr("Crack Time (est.)")};
    for (int i = 0; i < 4; ++i) {
        auto* name = new QLabel(names[i], card);
        name->setObjectName("analysisName");
        auto* value = new QLabel(card);
        value->setObjectName("analysisValue");
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto* mark = new QLabel(card);
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(name);
        row->addStretch();
        if (i < 3) {
            row->addWidget(value);
        }
        row->addWidget(mark);
        layout->addLayout(row);
        if (i == 3) {  // "~ 978 quintillion years" is too long to share the line with its name
            layout->addWidget(value);
            layout->setSpacing(14);
        }
        analysisValues_.push_back(value);
        analysisIcons_.push_back(mark);
        if (i == 3) {
            const QString tip = Text::tr("An estimate: an attacker who has stolen a copy and tries 10 billion guesses a second "
                                "would, on average, need this long.");
            name->setToolTip(tip);
            value->setToolTip(tip);
        }
        if (i == 2) {
            name->setToolTip(Text::tr("How unpredictable it is: each bit doubles the number of guesses needed."));
        }
    }
    return card;
}

QFrame* GeneratorPage::buildHistoryCard() {
    QFrame* card = glassCard("generatorCard", this);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(20, 20, 20, 16);
    layout->setSpacing(14);
    layout->addLayout(cardHeading("clock", Text::tr("Recent Generations"), card));
    // The rows scroll inside the card, so a revealed long password always shows in full.
    auto* rowsHost = new QWidget;
    historyRows_ = new QVBoxLayout(rowsHost);
    historyRows_->setContentsMargins(0, 0, 0, 0);
    historyRows_->setSpacing(10);
    historyRows_->addStretch(1);
    historyScroll_ = new QScrollArea(card);
    historyScroll_->setObjectName("detailScroll");
    historyScroll_->setWidgetResizable(true);
    historyScroll_->setFrameShape(QFrame::NoFrame);
    historyScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    historyScroll_->setWidget(rowsHost);
    roundScrollCorners(historyScroll_, QMargins(0, 0, 0, 0), 10);
    new OverlayScrollBar(historyScroll_, card);
    layout->addWidget(historyScroll_, 1);
    historyEmpty_ = new QLabel(Text::tr("Passwords you copy or save appear here for 5 minutes, hidden until you show them."),
                               card);
    historyEmpty_->setObjectName("generatorCaption");
    historyEmpty_->setWordWrap(true);
    layout->addWidget(historyEmpty_, 1, Qt::AlignTop);  // at the top, under the heading
    layout->addWidget(divider(card));
    clearHistory_ = new QPushButton(Text::tr("Clear History"), card);
    clearHistory_->setObjectName("clearHistory");
    clearHistory_->setIcon(icon("trash", QColor(palette::kColorSky), 20));
    clearHistory_->setIconSize(QSize(20, 20));
    clearHistory_->setCursor(Qt::PointingHandCursor);
    connect(clearHistory_, &QPushButton::clicked, this, [this] {
        history_.clear();
        refreshHistory();
    });
    layout->addWidget(clearHistory_, 0, Qt::AlignLeft);
    return card;
}

QFrame* GeneratorPage::buildSessionCard() {
    QFrame* card = glassCard("generatorCard", this);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(10);
    layout->addLayout(cardHeading("activity", Text::tr("This Session"), card));

    // Counts of what was done (never passwords).
    summarySection_ = new QWidget(card);
    auto* summaryIcon = new QLabel(summarySection_);
    summaryIcon->setPixmap(iconPixmap("zap", QColor(palette::kColorSky), 18));
    summaryText_ = new QLabel(summarySection_);
    summaryText_->setObjectName("generatorCaption");
    summaryText_->setWordWrap(true);
    auto* summaryLayout = new QHBoxLayout(summarySection_);
    summaryLayout->setContentsMargins(0, 0, 0, 0);
    summaryLayout->setSpacing(10);
    summaryLayout->addWidget(summaryIcon, 0, Qt::AlignTop);
    summaryLayout->addWidget(summaryText_, 1);
    layout->addWidget(summarySection_);

    // A tip that fits the options chosen.
    tipSection_ = new QWidget(card);
    auto* tipIcon = new QLabel(tipSection_);
    tipIcon->setPixmap(iconPixmap("lightbulb", QColor(palette::kWarning), 18));
    tipText_ = new QLabel(tipSection_);
    tipText_->setObjectName("generatorCaption");
    tipText_->setWordWrap(true);
    auto* tipLayout = new QHBoxLayout(tipSection_);
    tipLayout->setContentsMargins(0, 0, 0, 0);
    tipLayout->setSpacing(10);
    tipLayout->addWidget(tipIcon, 0, Qt::AlignTop);
    tipLayout->addWidget(tipText_, 1);
    layout->addWidget(tipSection_);

    // Keyboard shortcuts.
    keysSection_ = new FlowBox(card, 8);
    const std::pair<QString, QString> keys[] = {{Text::tr("Ctrl+R"), Text::tr("generate")},
                                                {Text::tr("Ctrl+C"), Text::tr("copy")},
                                                {Text::tr("Ctrl+S"), Text::tr("save")},
                                                {Text::tr("Ctrl+K"), Text::tr("jump anywhere")}};
    for (const auto& [combo, what] : keys) {
        auto* tip = new QWidget;
        auto* cap = new QLabel(combo, tip);
        cap->setObjectName("keycap");
        auto* text = new QLabel(what, tip);
        text->setObjectName("generatorCaption");
        auto* tipRow = new QHBoxLayout(tip);
        tipRow->setContentsMargins(0, 0, 0, 0);
        tipRow->setSpacing(6);
        tipRow->addWidget(cap);
        tipRow->addWidget(text);
        static_cast<FlowBox*>(keysSection_)->add(tip);
    }
    layout->addWidget(keysSection_);

    updateSummary();
    return card;
}

void GeneratorPage::updateSummary() {
    if (summaryText_ == nullptr) {
        return;
    }
    // Past the cap it shows "9999+" and stops counting.
    auto count = [](int n) { return n > kMaxSessionCount ? QString("%1+").arg(kMaxSessionCount) : QString::number(n); };
    summaryText_->setText(QString(Text::tr("%1 generated · %2 copied · %3 saved"))
                              .arg(count(generatedCount_))
                              .arg(count(copiedCount_))
                              .arg(count(savedCount_)));
    summaryText_->setToolTip(Text::tr("Since VAULT was unlocked. Only counts: no passwords are kept for this."));
}

void GeneratorPage::updateTip() {
    QString tip;
    if (mode_ == Mode::Pin) {
        tip = Text::tr("PINs are only safe where wrong guesses are limited, like a bank card or a phone.");
    } else if (mode_ == Mode::Passphrase) {
        tip = Text::tr("Passphrases are easy to type on a phone and to read out. Use at least 5 words for important accounts.");
    } else if (options_.length > 32) {
        tip = Text::tr("Some websites cut passwords at 32 or 64 characters. Check the site's limit, or signing in may fail.");
    } else if (!options_.symbols) {
        tip = Text::tr("Symbols make every character harder to guess. Turn them on unless the website refuses them.");
    } else if (options_.exclude_similar) {
        tip = Text::tr("Leaving out look-alike characters helps when you'll type the password by hand.");
    } else {
        tip = Text::tr("Use a different password for every website. If one site leaks, your other accounts stay safe.");
    }
    tipText_->setText(tip);
    fitRightColumn();
}

void GeneratorPage::fitRightColumn() {
    if (rightColumn_ == nullptr || sessionCard_ == nullptr || summarySection_ == nullptr) {
        return;
    }
    // Room left for the session card once the analysis card and the history card (with every row
    // it has, hidden) are placed: the history comes first.
    const int spacing = 16;
    const QMargins hm = historyCard_->layout()->contentsMargins();
    const int rowsHeight = history_.items().empty() ? 0 : historyScroll_->widget()->sizeHint().height();
    const int historyNeeded = std::max(historyCard_->minimumHeight(),
                                       hm.top() + hm.bottom() + 28 + 14 + rowsHeight + 14 + 1 + 14 +
                                           clearHistory_->sizeHint().height() +
                                           (history_.items().empty() ? historyEmpty_->heightForWidth(kRightColumnWidth - 40) + 14 : 0));
    int room = rightColumn_->height() - analysisCard_->sizeHint().height() - historyNeeded - 2 * spacing - 2;
    const QMargins margins = sessionCard_->layout()->contentsMargins();
    const int gap = sessionCard_->layout()->spacing();
    const int width = kRightColumnWidth - margins.left() - margins.right();
    // Always: the heading.
    int used = margins.top() + margins.bottom() + 24;
    bool anyShown = false;
    for (QWidget* section : {summarySection_, tipSection_, keysSection_}) {  // in order of importance
        const int h = section->hasHeightForWidth() ? section->heightForWidth(width) : section->sizeHint().height();
        const bool fits = used + gap + h <= room;
        section->setVisible(fits);
        if (fits) {
            used += gap + h;
            anyShown = true;
        }
    }
    sessionCard_->setVisible(anyShown);  // nothing fits: the history keeps the room
}

QList<QWidget*> GeneratorPage::glassPanels() const {
    return {optionsCard_, passwordCard_, presetsCard_, analysisCard_, historyCard_, sessionCard_};
}

void GeneratorPage::setRightColumnVisible(bool visible) {
    rightColumn_->setVisible(visible);
}

void GeneratorPage::choosePreset(Preset preset) {
    preset_ = preset;
    if (savedActive_ >= 0) {
        savedActive_ = -1;
        rebuildSaved();
    }
    switch (preset) {
    case Preset::Strong:
        mode_ = Mode::Password;
        options_ = core::GeneratorOptions{};
        options_.length = strongLength_;
        break;
    case Preset::Memorable:
        mode_ = Mode::Passphrase;
        break;
    case Preset::Pin:
        mode_ = Mode::Pin;
        break;
    case Preset::Custom:
        mode_ = Mode::Password;  // keeps the options as they are
        break;
    }
    if (QAbstractButton* tile = presets_->button(static_cast<int>(preset))) {
        tile->setChecked(true);
    }
    showModePage();
    syncControls();
    optionsTouched();  // the shown password stays until Generate
}

void GeneratorPage::ruleChanged(bool customRule) {
    if (syncing_) {
        return;
    }
    if (savedActive_ >= 0) {  // no longer exactly the saved preset
        savedActive_ = -1;
        rebuildSaved();
    }
    if (customRule && mode_ == Mode::Password && preset_ != Preset::Custom) {  // changed by hand: now it's Custom
        preset_ = Preset::Custom;
        presets_->button(static_cast<int>(Preset::Custom))->setChecked(true);
    }
    syncControls();
    optionsTouched();
}

void GeneratorPage::syncControls() {
    const bool wasSyncing = syncing_;
    syncing_ = true;
    for (const Toggle& toggle : toggles_) {
        toggle.row->setChecked(*toggle.target);
        const bool on = !toggle.enabled || toggle.enabled();
        toggle.row->setEnabled(on);
    }
    for (CheckRow* kind : {upper_, lower_, digits_, symbols_}) {
        kind->setToolTip(kind->isEnabled() ? QString() : Text::tr("At least one kind of character must stay on"));
    }
    for (Stepper& stepper : steppers_) {
        const bool on = !stepper.enabled || stepper.enabled();
        stepper.value->setValue(*stepper.target);
        stepper.row->setEnabled(on);
        stepper.row->setToolTip(on ? QString() : Text::tr("Switch this kind of character on first"));
        stepper.less->setEnabled(on && *stepper.target > stepper.low);
        stepper.more->setEnabled(on && *stepper.target < stepper.high);
    }
    for (const Choice& choice : choices_) {
        if (QAbstractButton* pill = choice.group->button(choice.get())) {
            pill->setChecked(true);
        }
    }
    allowedRow_->setEnabled(options_.symbols);
    for (auto [field, text] : {std::pair{allowedSymbols_, &options_.custom_symbols}, std::pair{excludeChars_, &options_.exclude_chars},
                               std::pair{phraseSymbols_, &passphrase_.symbol_set}}) {
        if (field->text().toStdString() != *text) {
            field->setText(QString::fromStdString(*text));
        }
    }
    allowedReset_->setEnabled(!options_.custom_symbols.empty());
    const bool custom = customSeparatorChosen_ && !passphrase_.random_separator;
    if (!custom) {
        keepFocusHere(customSeparator_);
    }
    customSeparator_->setVisible(custom);
    shapePreview_->setText(Text::tr("Shape:  ") + shapeOfPassphrase());
    if (tipText_ != nullptr) {
        updateTip();
    }

    // The length: characters, words or digits, for the current mode.
    int low = core::kMinPasswordLength;
    int high = core::kMaxPasswordLength;
    int value = options_.length;
    QString title = Text::tr("Password Length");
    QString caption = Text::tr("Length: %1 characters");
    if (mode_ == Mode::Passphrase) {
        low = core::kMinWords;
        high = core::kMaxWords;
        value = passphrase_.words;
        title = Text::tr("Number of Words");
        caption = Text::tr("%1 words");
    } else if (mode_ == Mode::Pin) {
        low = core::kMinPinLength;
        high = core::kMaxPinLength;
        value = pin_.digits;
        title = Text::tr("PIN Length");
        caption = Text::tr("%1 digits");
    }
    lengthSlider_->setRange(low, high);
    lengthSlider_->setValue(value);
    lengthTitle_->setText(title);
    lengthValue_->setRange(low, high);
    lengthValue_->setValue(value);
    lengthCaption_->setText(caption.arg(value));
    lessButton_->setEnabled(value > low);
    moreButton_->setEnabled(value < high);
    syncing_ = wasSyncing;
}

QString GeneratorPage::shapeOfPassphrase() const {
    using core::Capitalization;
    const std::size_t count = static_cast<std::size_t>(passphrase_.words);
    std::vector<QString> pieces;
    for (std::size_t i = 0; i < count; ++i) {
        QString word;
        switch (passphrase_.capitalization) {
        case Capitalization::None: word = "word"; break;
        case Capitalization::FirstLetter: word = Text::tr("Word"); break;
        case Capitalization::AllCaps: word = "WORD"; break;
        case Capitalization::Alternate: word = i % 2 == 1 ? "WORD" : "word"; break;
        case Capitalization::OneWord: word = i == 1 ? "WORD" : "word"; break;
        case Capitalization::RandomLetters: word = "wOrD"; break;
        }
        pieces.push_back(word);
    }
    // Where a chunk goes (an example spot for the random places).
    auto place = [&pieces, count](const QString& chunk, core::Placement placement) {
        if (chunk.isEmpty()) {
            return;
        }
        switch (placement) {
        case core::Placement::End: pieces.push_back(chunk); break;
        case core::Placement::Start: pieces.insert(pieces.begin(), chunk); break;
        case core::Placement::Between: pieces.insert(pieces.begin() + 1, chunk); break;
        case core::Placement::Attached: pieces[0] += chunk; break;
        case core::Placement::Spread:
            for (int i = 0; i < chunk.size(); ++i) {
                pieces[static_cast<std::size_t>(i) % count] += chunk[i];
            }
            break;
        }
    };
    place(QString(passphrase_.digits, '#'), passphrase_.digit_placement);
    place(QString(passphrase_.symbols, '!'), passphrase_.symbol_placement);
    QString shape;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        if (i > 0) {
            shape += passphrase_.random_separator ? QString("?") : QString::fromStdString(passphrase_.separator);
        }
        shape += pieces[i];
    }
    if (passphrase_.pad_to_length > shape.size()) {
        shape += QString(Text::tr("!…  (padded to %1)")).arg(passphrase_.pad_to_length);
    }
    return shape;
}

void GeneratorPage::setLength(int value) {
    if (syncing_) {
        return;
    }
    value = std::clamp(value, lengthSlider_->minimum(), lengthSlider_->maximum());
    int& target = mode_ == Mode::Passphrase ? passphrase_.words : mode_ == Mode::Pin ? pin_.digits : options_.length;
    if (target == value) {
        return;
    }
    target = value;
    ruleChanged(mode_ == Mode::Password);
}

core::GeneratedPassword GeneratorPage::make() const {
    if (mode_ == Mode::Password) {
        return core::generate_password(options_);
    }
    if (mode_ == Mode::Pin) {
        return core::generate_pin(pin_);
    }
    return core::generate_passphrase(passphrase_, wordList_ == 1 ? effShortWordList() : effWordList());
}

void GeneratorPage::generate(bool animate) {
    staleNote_->clear();  // the shown password matches the options again
    core::GeneratedPassword result = make();
    wipeCurrent();
    if (result.error != core::GeneratorError::None) {
        passwordText_->setText(Text::tr("Couldn't make a password: ") + problemText(result.error));
        updateAnalysis();
        return;
    }
    current_ = std::move(result.password);
    generatedCount_ = std::min(generatedCount_ + 1, kMaxSessionCount + 1);  // stops just past the cap
    updateSummary();
    entropy_ = result.entropy_bits;
    approximate_ = result.approximate;
    // Its description for Recent Generations (nothing secret): the size, and the preset it came from.
    const int size = static_cast<int>(current_.size());
    QString source = savedActive_ >= 0 ? saved_[static_cast<std::size_t>(savedActive_)].name
                                       : QString(preset_ == Preset::Strong      ? Text::tr("Strong")
                                                 : preset_ == Preset::Memorable ? Text::tr("Memorable")
                                                 : preset_ == Preset::Pin       ? "PIN"
                                                                                : Text::tr("Custom"));
    currentShape_ = mode_ == Mode::Passphrase ? QString(Text::tr("%1 words")).arg(passphrase_.words)
                    : mode_ == Mode::Pin      ? QString(Text::tr("%1 digits")).arg(size)
                                              : QString(Text::tr("%1 characters")).arg(size);
    currentShape_ += QString::fromUtf8(" · ") + source;
    currentStrength_ = core::strength_for(entropy_);
    scramble_->stop();
    if (animate && revealed_ && motion::enabled() && isVisible()) {
        scramble_->start();
    } else {
        showPassword();
    }
    updateAnalysis();
}

void GeneratorPage::showPassword() {
    if (current_.empty()) {
        passwordText_->clear();
        return;
    }
    const QString text = revealed_ ? QString::fromStdString(current_)
                                   : QString(std::min<int>(static_cast<int>(current_.size()), 24), QChar(0x2022));
    passwordText_->setText(colouredHtml(text, mode_ != Mode::Passphrase));
}

void GeneratorPage::updateAnalysis() {
    const core::PasswordAnalysis a = core::analyze(current_, current_.empty() ? 0 : entropy_);
    const bool animate = isVisible();
    strengthBar_->setLevel(current_.empty() ? 0 : static_cast<int>(a.strength) + 1, strengthColor(a.strength), animate);
    strengthText_->setText(current_.empty() ? QString() : strengthName(a.strength));
    strengthText_->setStyleSheet(QString("color: %1;").arg(strengthColor(a.strength).name()));
    strengthIcon_->setPixmap(current_.empty() ? QPixmap() : iconPixmap("shield-check", strengthColor(a.strength), 20));

    const bool rules[] = {a.length >= 12, a.has_lowercase, a.has_uppercase, a.has_digit && a.has_symbol};
    for (int i = 0; i < 4; ++i) {
        ruleIcons_[i]->setPixmap(rules[i] ? iconPixmap("circle-check", QColor(palette::kSuccess), 20)
                                          : iconPixmap("circle-check", QColor(palette::kTextDisabled), 20));
    }

    const bool strong = a.strength >= core::Strength::Strong;
    const QString values[] = {QString::number(a.length), QString("%1 / 4").arg(a.character_types),
                              QString(approximate_ ? Text::tr("~ %1 bits") : Text::tr("%1 bits")).arg(std::lround(a.entropy_bits)),
                              QStringLiteral("~ ") + describeDuration(a.crack_seconds)};
    const bool good[] = {a.length >= 12, a.character_types >= 3, strong, strong};
    for (int i = 0; i < 4; ++i) {
        analysisValues_[i]->setText(current_.empty() ? QString() : values[i]);
        analysisValues_[i]->setProperty("good", good[i]);
        analysisValues_[i]->style()->unpolish(analysisValues_[i]);
        analysisValues_[i]->style()->polish(analysisValues_[i]);
        analysisIcons_[i]->setPixmap(current_.empty() ? QPixmap()
                                     : good[i]         ? iconPixmap("circle-check", QColor(palette::kSuccess), 20)
                                                       : iconPixmap("circle-exclamation-point", QColor(palette::kWarning), 20));
    }
}

void GeneratorPage::copyCurrent() {
    if (current_.empty()) {
        return;
    }
    remember(Text::tr("Copied"));
    copiedCount_ = std::min(copiedCount_ + 1, kMaxSessionCount + 1);  // stops just past the cap
    updateSummary();
    emit copyRequested(QString::fromStdString(current_));
}

void GeneratorPage::saveCurrent() {
    if (current_.empty()) {
        return;
    }
    handOverBefore_ = actionOfCurrent();
    handOverId_ = remember(Text::tr("In a new credential, not saved yet"));
    emit saveRequested(QString::fromStdString(current_));
}

void GeneratorPage::showSaveMenu() {
    if (current_.empty()) {
        return;
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction* asNew = menu->addAction(icon("plus", QColor(palette::kTextSecondary), 16), Text::tr("Save as a new credential"));
    asNew->setShortcut(QKeySequence::Save);
    QAction* update = menu->addAction(icon("pencil", QColor(palette::kTextSecondary), 16), Text::tr("Update an existing credential\u2026"));
    connect(asNew, &QAction::triggered, this, &GeneratorPage::saveCurrent);
    connect(update, &QAction::triggered, this, [this] {
        if (current_.empty()) {
            return;
        }
        handOverBefore_ = actionOfCurrent();
        handOverId_ = remember(Text::tr("Choosing a credential\u2026"));
        emit updateRequested(QString::fromStdString(current_));
    });
    menu->setMinimumWidth(saveButton_->width());
    menu->popup(saveButton_->mapToGlobal(QPoint(0, saveButton_->height() + 6)));
}

void GeneratorPage::optionsTouched() {
    // Try the options once (the result is wiped straight away) to tell whether they can work.
    core::GeneratedPassword trial = make();
    const bool problem = trial.error != core::GeneratorError::None;
    core::wipe_secret(trial.password);
    QString note;
    if (problem) {
        note = Text::tr("These options can't make a password: ") + problemText(trial.error);
    } else if (!current_.empty()) {
        note = Text::tr("Options changed. Press Generate Password to use them.");
    } else {
        note = Text::tr("Press Generate Password to make one.");
    }
    staleNote_->setText(note);
    staleNote_->setProperty("warning", problem);
    staleNote_->style()->unpolish(staleNote_);
    staleNote_->style()->polish(staleNote_);
}

std::uint64_t GeneratorPage::remember(const QString& action) {
    if (!keepHistory_) {
        return 0;  // Recent Generations is off in Settings
    }
    const std::uint64_t id = history_.add(current_, QDateTime::currentSecsSinceEpoch(), action.toStdString(),
                                          currentShape_.toStdString(), currentStrength_);
    refreshHistory();
    return id;
}

void GeneratorPage::noteHandOver(const QString& action) {
    // Not saved after all: it goes back to what it said before (e.g. "Copied"), if anything.
    const bool notSaved = action == Text::tr("Not saved");
    const QString text = notSaved && !handOverBefore_.isEmpty() ? handOverBefore_ : action;
    if (action.startsWith("Saved to")) {
        savedCount_ = std::min(savedCount_ + 1, kMaxSessionCount + 1);  // stops just past the cap
        updateSummary();
    }
    if (handOverId_ != 0 && history_.set_action(handOverId_, text.toStdString())) {
        refreshHistory();
    }
}

QString GeneratorPage::actionOfCurrent() const {
    for (const auto& item : history_.items()) {
        if (item.password == current_) {
            return QString::fromStdString(item.action);
        }
    }
    return {};
}

namespace {
QString inCredential(const QString& title) {
    return title.isEmpty() ? QString(Text::tr("In a new credential, not saved yet"))
                           : Text::tr("In \u201c%1\u201d, not saved yet").arg(title);
}
}  // namespace

void GeneratorPage::handOverMade(const std::string& password, const QString& shape, core::Strength strength,
                                 const QString& title) {
    if (handOverId_ != 0) {
        history_.set_action(handOverId_, (handOverBefore_.isEmpty() ? QString(Text::tr("Not saved")) : handOverBefore_).toStdString());
    }
    handOverBefore_.clear();
    if (!keepHistory_) {
        handOverId_ = 0;
        return;
    }
    handOverId_ = history_.add(password, QDateTime::currentSecsSinceEpoch(), inCredential(title).toStdString(),
                               shape.toStdString(), strength);
    refreshHistory();
}

void GeneratorPage::refreshHistory() {
    // The rows are rebuilt: if one of their buttons (e.g. the eye just clicked) has the focus,
    // keep the focus on this page instead of letting Qt hand it to some other control.
    QWidget* focused = QApplication::focusWidget();
    if (focused != nullptr && historyCard_->isAncestorOf(focused)) {
        setFocus(Qt::OtherFocusReason);
    }
    while (historyRows_->count() > 1) {  // the rows, not the stretch at the end
        QLayoutItem* item = historyRows_->takeAt(0);
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    const auto& items = history_.items();
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    bool revealedFound = false;
    int rowIndex = 0;
    for (const core::GenerationHistory::Item& item : items) {
        const std::uint64_t id = item.id;
        const bool shown = id == revealedId_;
        revealedFound = revealedFound || shown;
        auto* row = new QFrame(historyScroll_->widget());
        row->setObjectName("historyRow");
        const std::int64_t left = std::max<std::int64_t>(0, history_.lifetime() - (now - item.created_at));
        row->setToolTip(QString(Text::tr("Clears in %1:%2")).arg(left / 60).arg(left % 60, 2, 10, QChar('0')));

        // The password: dots, or all of it, wrapping over as many lines as it needs.
        auto* text = new QLabel(row);
        text->setObjectName("historyPassword");
        text->setTextFormat(Qt::RichText);
        text->setWordWrap(true);
        text->setMinimumWidth(40);
        text->setText(shown ? colouredHtml(QString::fromStdString(item.password), item.shape.find("words") == std::string::npos)
                            : QString(12, QChar(0x2022)));
        // What tells it apart: a strength dot, what was done with it, its shape and age.
        auto* dot = new QLabel(row);
        QPixmap disc(10 * row->devicePixelRatioF(), 10 * row->devicePixelRatioF());
        disc.setDevicePixelRatio(row->devicePixelRatioF());
        disc.fill(Qt::transparent);
        {
            QPainter p(&disc);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(strengthColor(item.strength));
            p.drawEllipse(QRectF(1, 1, 8, 8));
        }
        dot->setPixmap(disc);
        dot->setToolTip(strengthName(item.strength));
        QStringList parts;
        if (!item.action.empty()) {
            parts << QString::fromStdString(item.action);
        }
        if (!item.shape.empty()) {
            parts << QString::fromStdString(item.shape);
        }
        parts << ageText(now - item.created_at);
        auto* about = new QLabel(parts.join(QString::fromUtf8(" · ")), row);
        about->setObjectName("generatorCaption");
        about->setWordWrap(true);
        auto* aboutRow = new QHBoxLayout;
        aboutRow->setSpacing(6);
        aboutRow->addWidget(dot, 0, Qt::AlignTop);
        aboutRow->addWidget(about, 1);
        auto* texts = new QVBoxLayout;
        texts->setSpacing(4);
        texts->addWidget(text);
        texts->addLayout(aboutRow);
        // How long it has left: a thin bar that drains over its 5 minutes (amber in the last one).
        auto* timeBar = new CountdownBar(row);
        timeBar->setFixedHeight(3);
        timeBar->setMinimumWidth(0);
    timeBar->setMaximumWidth(QWIDGETSIZE_MAX);  // CountdownBar starts at a fixed 160 px
    timeBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);  // the row's full width
        const qreal lifetime = history_.lifetime();
        timeBar->setFraction(left / lifetime);
        timeBar->setFillColor(left <= 60 ? QColor(palette::kWarning) : QColor(palette::kColorSky));
        if (left > 0) {
            auto* drain = new QPropertyAnimation(timeBar, "fraction", timeBar);
            drain->setDuration(static_cast<int>(left * 1000));
            drain->setStartValue(left / lifetime);
            drain->setEndValue(0.0);  // linear: it shows time
            drain->start(QAbstractAnimation::DeleteWhenStopped);
        }

        auto* eye = fieldButton(shown ? "eye-off" : "eye", shown ? Text::tr("Hide") : Text::tr("Show"), row);
        eye->setFixedSize(34, 34);
        auto* copy = fieldButton("copy", Text::tr("Copy"), row);
        copy->setFixedSize(34, 34);
        connect(eye, &QToolButton::clicked, this, [this, id, row] {
            growId_ = id;
            growFrom_ = row->height();
            revealedId_ = revealedId_ == id ? 0 : id;  // one row shows its password at a time
            QTimer::singleShot(0, this, &GeneratorPage::refreshHistory);  // not while its own click runs
        });
        connect(copy, &QToolButton::clicked, this, [this, id] {
            for (const auto& entry : history_.items()) {
                if (entry.id == id) {
                    copiedCount_ = std::min(copiedCount_ + 1, kMaxSessionCount + 1);  // stops just past the cap
                    updateSummary();
                    emit copyRequested(QString::fromStdString(entry.password));
                }
            }
        });
        auto* rowLayout = new QHBoxLayout;
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);
        rowLayout->addLayout(texts, 1);
        rowLayout->addWidget(eye, 0, Qt::AlignTop);
        rowLayout->addWidget(copy, 0, Qt::AlignTop);
        auto* rowOuter = new QVBoxLayout;
        rowOuter->setContentsMargins(0, 0, 0, 0);
        rowOuter->setSpacing(8);
        rowOuter->addLayout(rowLayout);
        rowOuter->addWidget(timeBar);
        rowOuter->setContentsMargins(16, 10, 10, 10);
        row->setLayout(rowOuter);
        historyRows_->insertWidget(rowIndex++, row);

        // The row just revealed or hidden grows or shrinks to its new height (kNormal).
        if (id == growId_ && growFrom_ > 0 && motion::enabled()) {
            row->setMaximumHeight(growFrom_);
            auto* grow = new QVariantAnimation(row);
            grow->setDuration(motion::kNormal);
            grow->setEasingCurve(motion::easing());
            grow->setStartValue(growFrom_);
            const int width = historyScroll_->viewport()->width();
            const int target = row->heightForWidth(width);
            grow->setEndValue(target > 0 ? target : row->sizeHint().height());
            connect(grow, &QVariantAnimation::valueChanged, row,
                    [row](const QVariant& value) { row->setMaximumHeight(value.toInt()); });
            connect(grow, &QVariantAnimation::finished, row, [row] { row->setMaximumHeight(QWIDGETSIZE_MAX); });
            grow->start(QAbstractAnimation::DeleteWhenStopped);
        }
    }
    growId_ = 0;
    growFrom_ = 0;
    if (!revealedFound) {
        revealedId_ = 0;  // it expired or was cleared
    }
    historyEmpty_->setVisible(items.empty());
    historyScroll_->setVisible(!items.empty());
    clearHistory_->setEnabled(!items.empty());
    QTimer::singleShot(0, this, &GeneratorPage::fitRightColumn);  // the rows' room changed
}

void GeneratorPage::wipeCurrent() {
    core::wipe_secret(current_);
}

void GeneratorPage::clearSecrets() {
    scramble_->stop();
    wipeCurrent();
    passwordText_->clear();
    history_.clear();
    revealedId_ = 0;
    handOverId_ = 0;
    generatedCount_ = copiedCount_ = savedCount_ = 0;
    updateSummary();
    refreshHistory();
    updateAnalysis();
    applyDefaults();  // the next unlock starts from the Settings defaults
}

void GeneratorPage::setHistoryOptions(bool keep, int minutes) {
    keepHistory_ = keep;
    history_.set_lifetime(static_cast<std::int64_t>(minutes) * 60);
    if (!keep) {
        history_.clear();
        revealedId_ = 0;
        handOverId_ = 0;
    }
    historyEmpty_->setText(keep ? QString(Text::tr("Passwords you copy or save appear here for %1, hidden until you show them."))
                                      .arg(minutesCount(minutes))
                                : QString(Text::tr("Recent Generations is off in Settings > Security & Privacy.")));
    refreshHistory();
}

void GeneratorPage::setDefaults(const QString& preset, int length, int words) {
    defaultPreset_ = preset;
    strongLength_ = length;
    defaultWords_ = words;
    if (!picking_) {
        applyDefaults();
    }
}

void GeneratorPage::applyDefaults() {
    passphrase_.words = defaultWords_;
    for (std::size_t i = 0; i < saved_.size(); ++i) {
        if (saved_[i].name == defaultPreset_) {
            applySaved(static_cast<int>(i));
            return;
        }
    }
    choosePreset(defaultPreset_ == Text::tr("Memorable") ? Preset::Memorable
                 : defaultPreset_ == "PIN"     ? Preset::Pin
                                               : Preset::Strong);
}

QStringList GeneratorPage::savedPresetNames() const {
    QStringList names;
    for (const SavedPreset& preset : saved_) {
        names << preset.name;
    }
    return names;
}

void GeneratorPage::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    generate();  // a fresh password each time the page opens
}

void GeneratorPage::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    scramble_->stop();
    wipeCurrent();  // nothing stays on the hidden page
    passwordText_->clear();
}

}  // namespace vault::ui
