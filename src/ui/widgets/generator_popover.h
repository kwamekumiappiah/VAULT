#pragma once

#include <QFrame>
#include <QPointer>
#include <QString>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/password_generator.h"
#include "ui/generator_support.h"

class QButtonGroup;
class QFrame;
class QLabel;
class QScrollArea;
class QVBoxLayout;
class QPushButton;
class QSlider;
class QVariantAnimation;

namespace vault::ui {

class NumberBox;
class StrengthBar;

// The editor's 🎲: a small generator that floats under the Password field. Strong / Memorable /
// PIN, the length, the kinds of characters (Strong only), the password with ⟳ and its strength.
// "Use password" (or Enter) hands it to the editor; Esc, Cancel or a click elsewhere close it.
// The password comes from the core (core/password_generator.h), and is wiped when it closes.
// The options stay as you left them while VAULT runs (they aren't secret).
// A child of the window, drawn over everything; it fades in and drops into place (kFast).
class GeneratorPopover : public QFrame {
    Q_OBJECT

public:
    explicit GeneratorPopover(QWidget* window);
    ~GeneratorPopover() override;

    // Opens under `anchor` (the Password field) with a fresh password. A click on `toggle` (the
    // 🎲 that opened it) while it is open only closes it.
    void open(QWidget* anchor, QWidget* toggle);
    // The user's saved rules from the Generator page, offered as extra choices (rules only).
    void setSavedRules(std::vector<SavedRules> rules);
    void dismiss();              // closes it and wipes the password

    // "Recent": the Generator page's Recent Generations, read in place when needed (never copied
    // here), with Use and Copy. Set by the editor; the page's history stays the only copy.
    std::function<const std::vector<core::GenerationHistory::Item>&()> recentSource;
    std::function<void(std::uint64_t)> onCopyRecent;
    std::function<void(std::uint64_t)> onUseRecent;  // before used(): the row says "In “X”…"
    // A password made here and used: it joins Recent Generations ("In “X”, not saved yet").
    std::function<void(const std::string&, const QString& shape, core::Strength)> onUseMade;
    void refreshRecent();  // rebuilds the Recent rows (only while that choice is showing)

signals:
    void used(const QString& password);
    void moreRequested();  // "More options…": the full Password Generator page

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;  // keeps clicks on its empty parts to itself

private:
    enum class Mode { Password, Passphrase, Pin, Recent };

    void chooseMode(Mode mode);
    void syncControls();
    void setLength(int value);
    void optionsTouched();  // the shown password stays; only ⟳ (or opening) makes a new one
    void generate(bool animate = true);
    void showPassword();
    // Puts it under the field (or above it, if there is no room below). `decide`: choose below or
    // above now (only when it opens); afterwards it stays on that side and keeps its size, so
    // switching between Strong, Memorable, PIN and Recent never moves it.
    void place(bool decide = false);
    int neededHeight();   // what the current choice needs at the fixed width
    int tallestHeight();  // the tallest of all the choices (with the "Options changed" note)
    void wipe();

    void chooseRule(int index);
    bool showsWords() const;  // the shown password is a passphrase (wraps after separators)

    Mode mode_ = Mode::Password;
    std::vector<SavedRules> rules_;
    int activeRule_ = -1;      // a saved rule in use instead of Strong / Memorable / PIN
    QWidget* rulesHost_ = nullptr;
    QButtonGroup* ruleButtons_ = nullptr;
    QWidget* lengthHost_ = nullptr;
    QLabel* ruleNote_ = nullptr;  // "Using your rules…" (length and kinds come from the rule)
    core::GeneratorOptions options_;
    core::PassphraseOptions passphrase_;
    int pinLength_ = 6;
    std::string current_;
    double entropy_ = 0;
    bool syncing_ = false;

    QButtonGroup* modes_ = nullptr;
    QLabel* lengthName_ = nullptr;
    NumberBox* lengthBox_ = nullptr;  // type the length, or drag the slider
    QLabel* lengthValue_ = nullptr;   // "characters", "words" or "digits"
    QLabel* staleNote_ = nullptr;     // options changed since this password was made
    QSlider* slider_ = nullptr;
    QWidget* kinds_ = nullptr;
    QButtonGroup* kindButtons_ = nullptr;  // not exclusive: A-Z, a-z, 0-9, !@#
    QLabel* password_ = nullptr;
    StrengthBar* bar_ = nullptr;
    QLabel* verdict_ = nullptr;
    QPushButton* useButton_ = nullptr;
    QFrame* field_ = nullptr;          // the password with ⟳ (hidden for Recent)
    QWidget* recentHost_ = nullptr;    // the Recent rows and their empty note
    QVBoxLayout* recentRows_ = nullptr;
    QLabel* recentEmpty_ = nullptr;
    std::uint64_t revealedId_ = 0;     // the one Recent row showing its password (0 = none)
    QScrollArea* recentScroll_ = nullptr;  // the rows scroll inside the fixed size
    int fixedHeight_ = 0;  // chosen when it opens: the tallest choice
    bool above_ = false;   // opened above the field (no room below)
    QVariantAnimation* opening_ = nullptr;
    QVariantAnimation* scramble_ = nullptr;
    QPointer<QWidget> anchor_;
    QPointer<QWidget> toggle_;
    int targetY_ = 0;
};

}  // namespace vault::ui
