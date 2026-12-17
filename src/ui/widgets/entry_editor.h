#pragma once

#include <QWidget>
#include <vector>

#include "core/entry.h"
#include "core/entry_edit.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QToolButton;

namespace vault::ui {

class GeneratorPopover;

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

    // Fills the form. `heading` is shown at the top ("New item", "Edit "GitHub"").
    // `knownTags`: the tags the items use now, suggested in the tags field.
    void start(Mode mode, const QString& heading, const core::EntryDraft& draft,
               const std::vector<core::Category>& categories, const std::vector<std::string>& knownTags);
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

signals:
    void saveRequested();
    void cancelRequested(bool byEscape);  // Esc may ask first if there are changes; Cancel doesn't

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

    Mode mode_ = Mode::New;
    bool dirty_ = false;
    bool filling_ = false;  // start() is filling the form: those changes don't count

    QLabel* heading_ = nullptr;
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
    QLabel* tagsMessage_ = nullptr;
    QPushButton* saveButton_ = nullptr;
};

}  // namespace vault::ui
