#pragma once

#include <QColor>
#include <QLineEdit>
#include <QString>
#include <QWidget>
#include <functional>
#include <string>
#include <vector>

#include "core/password_generator.h"
#include "core/strength.h"

class QVariantAnimation;

// What the Generator page and the editor's generator popover share: strength names and colours,
// the coloured password text, the EFF word list and the five-segment strength bar.
namespace vault::ui {

QString strengthName(core::Strength strength);    // "Weak" ... "Excellent"
QColor strengthColor(core::Strength strength);    // danger, warning, info, success, cyan
// How long `seconds` is, in the chosen language, for "time to crack" (L3; the core's
// describe_duration in English): "instantly", "3 hours", "12 thousand years".
QString describeDuration(double seconds);

// "Qv7#nK" with digits in sky blue and symbols in cyan; a zero-width space between characters
// lets a long password wrap anywhere (or, for passphrases, only after a separator).
QString colouredHtml(const QString& text, bool breakAnywhere = true);

// The bundled EFF word lists, each read once on first use. Not secret.
const std::vector<std::string>& effWordList();       // Large: 7,776 words (7,772 plain-letter ones)
const std::vector<std::string>& effShortWordList();  // Short 1: 1,296 shorter words (1,295 plain-letter ones)

// The strength scorer for typed passwords (M10): the bundled 10,000 common passwords and the EFF
// Large list, read once on first use.
const core::PasswordScorer& passwordScorer();

// A saved generator preset ("Save Rules" on the Generator page): rules only, never a password.
// The editor's 🎲 popover offers them too.
struct SavedRules {
    enum class Kind { Characters, Words, Pin };
    QString name;
    Kind kind = Kind::Characters;
    core::GeneratorOptions options;
    core::PassphraseOptions passphrase;
    core::PinOptions pin;
    int wordList = 0;  // 0: EFF Large, 1: EFF Short
};
core::GeneratedPassword generateWith(const SavedRules& rules);
// The same rules as stored in the vault file (core::GeneratorPreset) and back.
core::GeneratorPreset toPreset(const SavedRules& rules);
SavedRules fromPreset(const core::GeneratorPreset& preset);

// A number you can type or change with − / + next to it: digits only, within a range. A number
// over the top is shown as the top at once; one under the bottom (or an empty box) goes back to
// the current value when you leave the box. `onValue` gets every typed number that is in range.
class NumberBox : public QLineEdit {
public:
    explicit NumberBox(QWidget* parent);
    void setRange(int low, int high);
    void setValue(int value);  // shows it (unless a number is half typed in the box)
    std::function<void(int)> onValue;

private:
    int low_ = 0;
    int high_ = 99;
    int value_ = 0;
};

// Six segments (one per strength level) that fill smoothly (kNormal), in the strength's colour.
class StrengthBar : public QWidget {
public:
    explicit StrengthBar(QWidget* parent);
    void setLevel(int segments, const QColor& colour, bool animate);  // 0..6 segments

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QVariantAnimation* animation_ = nullptr;
    qreal filled_ = 0;
    QColor colour_;
};

}  // namespace vault::ui
