#include "ui/generator_support.h"
#include "ui/text.h"

#include <QFile>
#include <QLocale>
#include <QRegularExpressionValidator>
#include <QPainter>
#include <QVariantAnimation>
#include <algorithm>
#include <utility>

#include "ui/motion.h"
#include "ui/palette.h"

namespace vault::ui {

QString strengthName(core::Strength strength) {
    switch (strength) {
    case core::Strength::Weak: return Text::tr("Weak");
    case core::Strength::Fair: return Text::tr("Fair");
    case core::Strength::Good: return Text::tr("Good");
    case core::Strength::Strong: return Text::tr("Strong");
    case core::Strength::VeryStrong: return Text::tr("Very Strong");
    case core::Strength::Excellent: return Text::tr("Excellent");
    }
    return {};
}

QString describeDuration(double seconds) {
    if (!(seconds >= 1)) {
        return Text::tr("instantly");
    }
    constexpr double kMinute = 60, kHour = 3600, kDay = 86400, kYear = 365.25 * kDay;
    const auto whole = [](double value) { return static_cast<int>(std::min(value, 2.0e9)); };
    if (seconds < kMinute) {
        return Text::tr("%n second(s)", nullptr, whole(seconds));
    }
    if (seconds < kHour) {
        return Text::tr("%n minute(s)", nullptr, whole(seconds / kMinute));
    }
    if (seconds < kDay) {
        return Text::tr("%n hour(s)", nullptr, whole(seconds / kHour));
    }
    if (seconds < kYear) {
        return Text::tr("%n day(s)", nullptr, whole(seconds / kDay));
    }
    const double years = seconds / kYear;
    if (years < 1000) {
        return Text::tr("%n year(s)", nullptr, whole(years));
    }
    if (years >= 1e21) {
        return Text::tr("more than a sextillion years");
    }
    const std::pair<double, QString> scales[] = {
        {1e18, Text::tr("%1 quintillion years")}, {1e15, Text::tr("%1 quadrillion years")},
        {1e12, Text::tr("%1 trillion years")},    {1e9, Text::tr("%1 billion years")},
        {1e6, Text::tr("%1 million years")},      {1e3, Text::tr("%1 thousand years")}};
    for (const auto& [size, words] : scales) {
        if (years >= size) {
            const double value = years / size;
            // "3.5", "12", "3" (not "3.0"), with the language's decimal mark.
            QString number = QLocale().toString(value, 'f', value < 10 ? 1 : 0);
            const QString zero = QLocale().decimalPoint() + QStringLiteral("0");
            if (number.endsWith(zero)) {
                number.chop(zero.size());
            }
            return words.arg(number);
        }
    }
    return Text::tr("%n year(s)", nullptr, whole(years));
}

QColor strengthColor(core::Strength strength) {
    switch (strength) {
    case core::Strength::Weak: return QColor(palette::kDanger);
    case core::Strength::Fair: return QColor(palette::kWarning);
    case core::Strength::Good: return QColor(palette::kInfo);
    case core::Strength::Strong:
    case core::Strength::VeryStrong: return QColor(palette::kSuccess);
    case core::Strength::Excellent: return QColor(palette::kColorCyan);
    }
    return QColor(palette::kTextMuted);
}

QString colouredHtml(const QString& text, bool breakAnywhere) {
    QString html;
    for (const QChar c : text) {
        QString escaped = QString(c).toHtmlEscaped();
        if (c.isDigit()) {
            html += QString("<span style=\"color:%1\">%2</span>").arg(palette::kColorSky, escaped);
        } else if (!c.isLetter() && c != QChar(0x2022)) {
            html += QString("<span style=\"color:%1\">%2</span>").arg(palette::kColorCyan, escaped);
        } else {
            html += escaped;
        }
        if (breakAnywhere || !c.isLetterOrNumber()) {
            html += QChar(0x200B);
        }
    }
    return html;
}

namespace {

std::vector<std::string> readWordList(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray text = file.readAll();
    return core::parse_word_list(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
}

}  // namespace

const std::vector<std::string>& effWordList() {
    static const std::vector<std::string> words = readWordList(":/wordlists/eff_large_wordlist.txt");
    return words;
}

const core::PasswordScorer& passwordScorer() {
    static const core::PasswordScorer scorer = [] {
        QFile file(":/wordlists/common_passwords_10k.txt");
        QByteArray text;
        if (file.open(QIODevice::ReadOnly)) {
            text = file.readAll();
        }
        const std::vector<std::string> common =
            core::parse_ranked_list(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
        return core::PasswordScorer(common, effWordList());
    }();
    return scorer;
}

const std::vector<std::string>& effShortWordList() {
    static const std::vector<std::string> words = readWordList(":/wordlists/eff_short_wordlist_1.txt");
    return words;
}

core::GeneratorPreset toPreset(const SavedRules& rules) {
    core::GeneratorPreset preset;
    preset.name = rules.name.toStdString();
    preset.kind = rules.kind == SavedRules::Kind::Words ? core::GeneratorPreset::Kind::Words
                  : rules.kind == SavedRules::Kind::Pin ? core::GeneratorPreset::Kind::Pin
                                                        : core::GeneratorPreset::Kind::Characters;
    preset.options = rules.options;
    preset.passphrase = rules.passphrase;
    preset.pin = rules.pin;
    preset.word_list = rules.wordList;
    return preset;
}

SavedRules fromPreset(const core::GeneratorPreset& preset) {
    SavedRules rules;
    rules.name = QString::fromStdString(preset.name);
    rules.kind = preset.kind == core::GeneratorPreset::Kind::Words ? SavedRules::Kind::Words
                 : preset.kind == core::GeneratorPreset::Kind::Pin ? SavedRules::Kind::Pin
                                                                   : SavedRules::Kind::Characters;
    rules.options = preset.options;
    rules.passphrase = preset.passphrase;
    rules.pin = preset.pin;
    rules.wordList = preset.word_list;
    return rules;
}

core::GeneratedPassword generateWith(const SavedRules& rules) {
    switch (rules.kind) {
    case SavedRules::Kind::Words:
        return core::generate_passphrase(rules.passphrase, rules.wordList == 1 ? effShortWordList() : effWordList());
    case SavedRules::Kind::Pin:
        return core::generate_pin(rules.pin);
    case SavedRules::Kind::Characters:
        break;
    }
    return core::generate_password(rules.options);
}

NumberBox::NumberBox(QWidget* parent) : QLineEdit(parent) {
    setObjectName("generatorStepEdit");
    setAlignment(Qt::AlignCenter);
    setMaxLength(2);
    setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]*"), this));  // digits only
    connect(this, &QLineEdit::textEdited, this, [this](const QString& text) {
        if (text.isEmpty()) {
            return;  // still typing
        }
        int value = text.toInt();
        if (value > high_) {
            value = high_;
            setText(QString::number(value));
        }
        if (value >= low_ && onValue) {
            onValue(value);
        }
    });
    connect(this, &QLineEdit::editingFinished, this, [this] { setText(QString::number(value_)); });
}

void NumberBox::setRange(int low, int high) {
    low_ = low;
    high_ = high;
    setToolTip(QString(Text::tr("Type a number from %1 to %2")).arg(low).arg(high));
}

void NumberBox::setValue(int value) {
    // A number half typed ("1" on the way to "12") is left alone when the value is only being
    // shown again; a real change (another preset, the slider, - or +) always shows.
    const bool changed = value != value_;
    value_ = value;
    const QString shown = QString::number(value);
    const bool halfTyped = hasFocus() && (text().isEmpty() || text().toInt() < low_);
    if (text() != shown && (changed || !halfTyped)) {
        setText(shown);
    }
}

StrengthBar::StrengthBar(QWidget* parent) : QWidget(parent) {
    setFixedHeight(12);
    animation_ = new QVariantAnimation(this);
    animation_->setDuration(motion::kNormal);
    animation_->setEasingCurve(motion::easing());
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        filled_ = value.toReal();
        update();
    });
}

void StrengthBar::setLevel(int segments, const QColor& colour, bool animate) {
    colour_ = colour;
    animation_->stop();
    if (animate && motion::enabled()) {
        animation_->setStartValue(filled_);
        animation_->setEndValue(qreal(segments));
        animation_->start();
    } else {
        filled_ = segments;
        update();
    }
}

void StrengthBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    constexpr int kSegments = 6;  // one per strength level
    constexpr qreal kGap = 4;
    const qreal w = (width() - kGap * (kSegments - 1)) / kSegments;
    for (int i = 0; i < kSegments; ++i) {
        const QRectF segment(i * (w + kGap), 0, w, height());
        p.setBrush(QColor(palette::kBgElevated));
        p.drawRoundedRect(segment, height() / 2.0, height() / 2.0);
        const qreal part = std::clamp(filled_ - i, 0.0, 1.0);  // this segment's share of the fill
        if (part > 0) {
            p.save();
            p.setClipRect(QRectF(segment.left(), 0, segment.width() * part, height()));
            p.setBrush(colour_);
            p.drawRoundedRect(segment, height() / 2.0, height() / 2.0);
            p.restore();
        }
    }
}

}  // namespace vault::ui
