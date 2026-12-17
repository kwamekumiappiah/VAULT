#pragma once

#include <QWidget>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/entry.h"
#include "core/entry_edit.h"
#include "core/password_generator.h"  // GenerationHistory, Strength

class QComboBox;
class QFrame;
class QStringListModel;
class QTimer;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QToolButton;

namespace vault::ui {

class GeneratorPopover;
class StrengthBar;
struct SavedRules;

class TagInput;

// The form for adding or editing an item, shown in the detail card in place of the item's
// details. It edits an EntryDraft; the vault screen checks and saves it (core::entry_edit).
// Nothing typed here is logged, and clearAll() empties every field when the editor closes,
// so no typed password stays behind in a hidden form.
class EntryEditor : public QWidget {
    Q_OBJECT

public:
    enum class Mode { New, Edit };

    explicit EntryEditor(QWidget* parent = nullptr);

    // Fills the form. `heading` is shown at the top ("New credential", "Edit "GitHub"").
    // `knownTags`: the tags the items use now, suggested in the tags field.
    // `knownUsernames`: usernames other credentials use, suggested in the username field.
    void start(Mode mode, const QString& heading, const core::EntryDraft& draft,
               const std::vector<core::Category>& categories, const std::vector<std::string>& knownTags,
               const std::vector<std::string>& knownUsernames);
    // The categories changed while editing (one made, renamed, deleted or moved): the list is
    // refreshed, keeping the choice (or Uncategorized, if the chosen one is gone).
    void setCategories(const std::vector<core::Category>& categories);
    core::EntryDraft draft() const;
    Mode mode() const { return mode_; }
    bool isDirty() const { return dirty_; }  // anything changed since start()

    void focusTitle();  // the title, all selected
    void focusTags();

    // Adds a tag still typed in the tags box. False (with a message) if it can't be added.
    bool commitPendingTag();
    // Shows why the draft can't be saved, next to the field concerned, which shakes.
    void showProblem(core::EntryProblem problem);

    void clearAll();  // empties every field (also the password) and any message

    // A password from the generator replaces the one in the field (marked as a change, with a note
    // under the field). Nothing is kept: Save keeps it, Cancel drops it.
    void setGeneratedPassword(const QString& password);

    QString currentTitle() const;  // what the Title box holds now (for "Making a password for …")
    // Gives the 🎲 popover the saved rules from the Generator page each time it opens.
    std::function<std::vector<SavedRules>()> savedRulesSource;
    // The 🎲's "Recent" choice and its hand-overs, wired to the Generator page (see GeneratorPopover).
    std::function<const std::vector<core::GenerationHistory::Item>&()> recentSource;
    std::function<void(std::uint64_t)> copyRecent;
    std::function<void(std::uint64_t, const QString& title)> recentUsed;
    std::function<void(const std::string&, const QString& shape, core::Strength, const QString& title)> madeUsed;
    void recentChanged();  // Recent Generations changed: an open 🎲 showing Recent follows

signals:
    void saveRequested();
    void cancelRequested(bool byEscape);  // Esc may ask first if there are changes; Cancel doesn't
    void fullGeneratorRequested();        // "More options…" in the 🎲 popover

protected:
    void keyPressEvent(QKeyEvent* event) override;  // Esc

private:
    void markDirty();
    void setFieldMessage(QLabel* label, const QString& message);
    void setInvalid(QWidget* field, bool invalid);  // a red outline
    // As you type: a red outline and a message the moment a field is longer than it may be.
    void checkLength(QLineEdit* field, QLabel* message, std::size_t limit);
    void shake(QWidget* widget);
    void setPasswordVisible(bool visible);
    void updatePreview();         // the card at the top: monogram, title, description, category, star
    void updatePasswordChecks();  // the strength bar and the four basic checks under the password
    void updatePasswordNote();    // "from the generator" / "you're changing this password"
    void checkWebsite();          // once typing pauses: a tick, or a hint
    void setUrlState(const QString& state, const QString& message);  // "", "ok", "hint" or "error"
    void updateNotesCounter();    // "1,950 / 2,000" near the limit

    Mode mode_ = Mode::New;
    bool dirty_ = false;
    bool filling_ = false;  // start() is filling the form: those changes don't count

    QLabel* heading_ = nullptr;
    QLabel* unsavedDot_ = nullptr;
    QLabel* previewIcon_ = nullptr;
    QLabel* previewTitle_ = nullptr;
    QLabel* previewSubtitle_ = nullptr;
    QFrame* previewChip_ = nullptr;
    QLabel* previewChipIcon_ = nullptr;
    QLabel* previewChipText_ = nullptr;
    QToolButton* favoriteButton_ = nullptr;
    QString previewLetter_;
    QString previewCategory_;
    bool favorite_ = false;
    bool generated_ = false;          // the password came from the 🎲 and wasn't typed over
    std::string originalPassword_;    // Edit: the saved one, to notice a change (wiped on close)
    StrengthBar* strengthBar_ = nullptr;   // live strength estimate of the password
    QLabel* strengthLabel_ = nullptr;      // "Weak · keyboard pattern" or "Strong"
    QLabel* strengthHint_ = nullptr;       // one fixed sentence of advice (never any of the password)
    QLabel* checkIcons_[4] = {};
    QLabel* checkTexts_[4] = {};
    int checkStates_[4] = {-1, -1, -1, -1};
    QTimer* urlTimer_ = nullptr;
    QStringListModel* usernameModel_ = nullptr;
    QLabel* notesCounter_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QLineEdit* title_ = nullptr;
    QLineEdit* subtitle_ = nullptr;
    QLineEdit* url_ = nullptr;
    QLineEdit* username_ = nullptr;
    QLineEdit* password_ = nullptr;
    QToolButton* showPassword_ = nullptr;
    QToolButton* generateButton_ = nullptr;
    GeneratorPopover* generator_ = nullptr;  // the 🎲's popover (made on first use)
    QLabel* passwordNote_ = nullptr;  // "New password from the generator. Save to keep it."
    QComboBox* category_ = nullptr;
    TagInput* tags_ = nullptr;
    QPlainTextEdit* notes_ = nullptr;
    QLabel* titleMessage_ = nullptr;
    QLabel* subtitleMessage_ = nullptr;
    QLabel* urlMessage_ = nullptr;
    QLabel* usernameMessage_ = nullptr;
    QLabel* tagsMessage_ = nullptr;
    QPushButton* saveButton_ = nullptr;
};

}  // namespace vault::ui
