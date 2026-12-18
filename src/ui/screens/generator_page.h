#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <string>
#include <vector>

#include "core/password_generator.h"
#include "ui/generator_support.h"

class QButtonGroup;
class QFrame;
class QLabel;
class QPropertyAnimation;
class QScrollArea;
class QGridLayout;
class QLineEdit;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTimer;
class QToolButton;
class QVariantAnimation;
class QVBoxLayout;

namespace vault::ui {

class CountdownBar;
class FlowBox;

class CheckRow;
class PresetTile;


// The Password Generator page (docs/design/reference/generator.png), shown in place of the list
// and detail cards when "Password Generator" is chosen in the sidebar. Three columns, lined up
// with the vault's: Generator Options | Generated Password + Generation Presets | Password
// Analysis + Recent Generations. The passwords come from the core (core/password_generator.h);
// this page only shows them.
//
// Secrets: the shown password is wiped when the page is hidden or the vault locks (a fresh one is
// made each time the page opens). Recent Generations keeps the last 3 passwords copied or saved,
// in memory only, hidden as dots, for 5 minutes at most; Clear History and locking wipe them.
class GeneratorPage : public QWidget {
    Q_OBJECT

public:
    explicit GeneratorPage(QWidget* parent = nullptr);
    ~GeneratorPage() override;

    QList<QWidget*> glassPanels() const;     // the five cards (they glow into the background)
    void setRightColumnVisible(bool visible);  // hidden on narrow windows, like the dashboard
    void clearSecrets();                       // on lock: the password and the history
    // What became of the password last handed to the vault (Save to Vault), shown in its Recent
    // Generations row: e.g. "Saved to “Netflix”" or "Not saved".
    void noteHandOver(const QString& action);

    // Settings: whether Recent Generations keeps passwords, and for how many minutes. Off clears it.
    void setHistoryOptions(bool keep, int minutes);
    // Settings: the preset the page starts with ("Strong", "Memorable", "PIN" or a saved preset's
    // name; an unknown name means Strong), Strong's length and Memorable's number of words.
    // Applied now (unless choosing a password for a credential) and again after each lock.
    void setDefaults(const QString& preset, int length, int words);
    QStringList savedPresetNames() const;  // for the Settings choice

    // The saved presets as plain rules, for the editor's 🎲 popover (never a password).
    std::vector<SavedRules> savedRules() const;
    void setSavedRules(const std::vector<SavedRules>& rules);  // the presets of the vault just unlocked

    // A password the editor's 🎲 made and used: it joins Recent Generations, saying
    // "In “X”, not saved yet" until it is saved or dropped.
    void handOverMade(const std::string& password, const QString& shape, core::Strength strength, const QString& title);
    // "For this credential" (from the editor's 🎲 → More options…): a strip at the top names the
    // credential being edited, and Save to Vault becomes "Use Password". `title` may be empty.
    void startPicking(const QString& title);
    void stopPicking();  // back to the normal page (the strip slides away)
    bool picking() const { return picking_; }

signals:
    void copyRequested(const QString& password);
    void saveRequested(const QString& password);    // "Save to Vault": a new item with it
    void updateRequested(const QString& password);  // "Update an existing item..."
    void pickUsed(const QString& password);  // "Use Password" while picking for a credential
    void pickCancelled();                    // "Back" while picking (nothing changes)
    void savedRulesChanged();                // a preset was saved, renamed or deleted (to store it)

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    enum class Mode { Password, Passphrase, Pin };
    enum class Preset { Strong, Memorable, Pin, Custom };

    QFrame* buildOptionsCard();
    QFrame* buildPasswordCard();
    QFrame* buildPresetsCard();
    QFrame* buildAnalysisCard();
    QFrame* buildHistoryCard();

    void choosePreset(Preset preset);
    void syncControls();              // every control shows its option (and the length its mode's)
    void setLength(int value);
    void generate(bool animate = true);
    void showPassword();              // the text (or dots), coloured by kind
    void updateAnalysis();
    void copyCurrent();
    void saveCurrent();
    void showSaveMenu();              // Save to Vault: a new item, or update an existing one
    // Builders for the rule controls (each binds a control to the option it changes).
    // `customRule`: changing it on the Strong preset switches to Custom.
    void addStepper(QVBoxLayout* layout, QWidget* parent, const QString& name, int& target, int low, int high,
                    bool customRule, std::function<bool()> enabled = {});
    CheckRow* addToggle(QVBoxLayout* layout, QWidget* parent, const QString& text, const QString& hint, bool& target,
                        bool customRule, std::function<bool()> enabled = {});
    QButtonGroup* addChoice(QVBoxLayout* layout, QWidget* parent, const QString& title,
                            const std::vector<QString>& names, std::function<int()> get, std::function<void(int)> set);
    QLabel* addSection(QVBoxLayout* layout, QWidget* parent, const QString& title, bool divider = true);
    void ruleChanged(bool customRule);  // a control changed its option
    [[nodiscard]] core::GeneratedPassword make() const;  // one password from the current options
    [[nodiscard]] QString shapeOfPassphrase() const;     // e.g. "Word-Word-Word-##"
    // An option, the length or the preset changed. The shown password stays (only Generate makes a
    // new one); a note says the options changed, or why they can't make a password.
    void optionsTouched();
    std::uint64_t remember(const QString& action);  // into Recent Generations; returns its id
    void refreshHistory();
    void wipeCurrent();

    // Settings
    Mode mode_ = Mode::Password;
    Preset preset_ = Preset::Strong;
    core::GeneratorOptions options_;
    core::PassphraseOptions passphrase_;
    core::PinOptions pin_;

    // The current password (wiped when hidden) and the history
    std::string current_;
    double entropy_ = 0;
    bool approximate_ = false;  // the strength is an estimate (shape rules or limits were used)
    bool revealed_ = true;
    core::GenerationHistory history_;
    std::uint64_t revealedId_ = 0;   // the one row showing its password (0 = none)
    std::uint64_t growId_ = 0;       // the row to grow or shrink smoothly on the next refresh
    int growFrom_ = 0;               //   from this height
    std::uint64_t handOverId_ = 0;   // the password last given to the vault's editor
    bool keepHistory_ = true;  // Settings: Recent Generations on
    int strongLength_ = 20;    // Settings: the Strong preset's length
    int defaultWords_ = 5;
    QString defaultPreset_ = "Strong";
    void applyDefaults();
    QString handOverBefore_;         // what its row said before (shown again if it isn't saved)
    [[nodiscard]] QString actionOfCurrent() const;  // the shown password's row text, if it has a row
    QScrollArea* historyScroll_ = nullptr;

    // "This Session": counts, a tip for the options, and shortcuts. Its lower
    // parts hide when the column is short (shortcuts first, then the tip, then the counts).
    QFrame* sessionCard_ = nullptr;
    QFrame* buildSessionCard();
    QWidget* summarySection_ = nullptr;
    QWidget* tipSection_ = nullptr;
    QWidget* keysSection_ = nullptr;
    QLabel* summaryText_ = nullptr;
    QLabel* tipText_ = nullptr;
    int generatedCount_ = 0;
    int copiedCount_ = 0;
    int savedCount_ = 0;
    void updateSummary();
    void updateTip();           // the tip that fits the current options
    void fitRightColumn();      // which of the session card's parts have room
    QString currentShape_;           // the shown password's "20 characters · Strong"
    core::Strength currentStrength_ = core::Strength::Weak;

    // Options card
    QFrame* optionsCard_ = nullptr;
    QLabel* lengthTitle_ = nullptr;
    NumberBox* lengthValue_ = nullptr;
    QToolButton* lessButton_ = nullptr;
    QToolButton* moreButton_ = nullptr;
    QSlider* lengthSlider_ = nullptr;
    QLabel* lengthCaption_ = nullptr;
    QStackedWidget* modeOptions_ = nullptr;
    CheckRow* upper_ = nullptr;
    CheckRow* lower_ = nullptr;
    CheckRow* digits_ = nullptr;
    CheckRow* symbols_ = nullptr;
    // Every rule control is bound to the option it changes, so syncControls() shows them all.
    struct Stepper {  // a number: type it, or use - and +
        QWidget* row = nullptr;
        NumberBox* value = nullptr;
        QToolButton* less = nullptr;
        QToolButton* more = nullptr;
        int* target = nullptr;
        int low = 0;
        int high = 0;
        std::function<bool()> enabled;  // empty = always
    };
    struct Toggle {  // a checkbox
        CheckRow* row = nullptr;
        bool* target = nullptr;
        std::function<bool()> enabled;
    };
    struct Choice {  // a row of pills, one chosen
        QButtonGroup* group = nullptr;
        std::function<int()> get;
    };
    std::vector<Stepper> steppers_;
    std::vector<Toggle> toggles_;
    std::vector<Choice> choices_;
    QLineEdit* allowedSymbols_ = nullptr;   // Custom: the symbols a website allows
    QPushButton* allowedReset_ = nullptr;   // greyed out while nothing is typed
    QWidget* allowedRow_ = nullptr;
    QLineEdit* excludeChars_ = nullptr;     // Custom: characters never to use
    QLineEdit* phraseSymbols_ = nullptr;    // Memorable: the symbols it may use
    QLineEdit* customSeparator_ = nullptr;  // Memorable: your own separator (shown for "Custom")
    QLabel* shapePreview_ = nullptr;        // Memorable: "Word-Word-Word-##" without generating
    int wordList_ = 0;                      // 0 = EFF Large, 1 = EFF Short
    bool customSeparatorChosen_ = false;
    bool syncing_ = false;  // controls being set from code: no ruleChanged()

    // Saved presets ("Save my rules"): rules only, never passwords. Kept in memory while VAULT runs
    // (saved to disk with Settings in M12).
    struct SavedPreset {
        QString name;
        Mode mode = Mode::Password;
        core::GeneratorOptions options;
        core::PassphraseOptions passphrase;
        core::PinOptions pin;
        int wordList = 0;
        bool customSeparator = false;
    };
    static constexpr int kMaxSavedPresets = 12;
    static constexpr int kMaxPresetName = 24;
    std::vector<SavedPreset> saved_;
    int savedActive_ = -1;        // the saved preset in use, until a rule changes
    int renaming_ = -1;           // -1 = the name box makes a new preset
    QPushButton* saveRulesButton_ = nullptr;
    QWidget* nameRow_ = nullptr;  // the name box with Save and Cancel
    QLineEdit* presetName_ = nullptr;
    QLabel* presetNote_ = nullptr;  // "Name it…" or why a name can't be used
    FlowBox* savedRow_ = nullptr;
    QLabel* savedEmpty_ = nullptr;
    void startNaming(int index);    // -1 = save the current rules as a new preset
    void finishNaming();
    void cancelNaming();
    void applySaved(int index);
    void deleteSaved(int index);
    void rebuildSaved(int appeared = -1);  // `appeared` fades in with a glow

    // Password card
    QFrame* passwordCard_ = nullptr;
    QLabel* passwordText_ = nullptr;
    QLabel* staleNote_ = nullptr;  // "Options changed. Press Generate Password to use them."
    QToolButton* revealButton_ = nullptr;
    QPushButton* saveButton_ = nullptr;
    QPushButton* generateButton_ = nullptr;
    QPushButton* copyButton_ = nullptr;
    QGridLayout* buttonsGrid_ = nullptr;          // Generate | Copy | Save, or Generate above Copy | Save
    QGridLayout* rulesGrid_ = nullptr;            // the 4 strength checks: 2 columns, or 1 when narrow
    std::vector<QLayout*> ruleRows_;
    QWidget* middleColumn_ = nullptr;             // the password and presets cards (each scrolls inside)
    bool compact_ = false;
    void fitMiddleToWidth(int width, bool force = false);
    QWidget* buildPickStrip();
    void usePicked();
    void setSaveButtonForPicking(bool picking);

    bool picking_ = false;
    QString pickTitle_;
    QWidget* pickHolder_ = nullptr;   // the strip and its gap; its height slides open and shut
    QLabel* pickText_ = nullptr;
    QVariantAnimation* pickSlide_ = nullptr;
    QLabel* saveIcon_ = nullptr;
    QLabel* saveText_ = nullptr;
    QLabel* saveChevron_ = nullptr;
    void showModePage();  // the options page for the mode; the others don't count for its size
    void keepFocusHere(QWidget* going);  // `going` is about to hide: the page keeps the focus             // re-lays the password card for the column's width
    StrengthBar* strengthBar_ = nullptr;
    QLabel* strengthIcon_ = nullptr;
    QLabel* strengthText_ = nullptr;
    QList<QLabel*> ruleIcons_;
    QVariantAnimation* scramble_ = nullptr;

    // Presets card
    QFrame* presetsCard_ = nullptr;
    QButtonGroup* presets_ = nullptr;

    // Analysis card
    QWidget* rightColumn_ = nullptr;
    QFrame* analysisCard_ = nullptr;
    QList<QLabel*> analysisValues_;
    QList<QLabel*> analysisIcons_;

    // History card
    QFrame* historyCard_ = nullptr;
    QVBoxLayout* historyRows_ = nullptr;
    QLabel* historyEmpty_ = nullptr;
    QPushButton* clearHistory_ = nullptr;
    QTimer* historyTimer_ = nullptr;
};

}  // namespace vault::ui
