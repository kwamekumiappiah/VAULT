#pragma once

#include <QFrame>
#include <QList>
#include <string>
#include <vector>

class QLineEdit;
class QPushButton;
class QScrollArea;

namespace vault::ui {

// A field of tags shown as pills, each with an × to remove it, followed by a box to type a new
// one. The pills wrap onto more lines when they don't fit.
//
// While the box has the focus, a panel under it suggests tags the vault already uses (minus
// the ones this item has) as pills that fill each row and wrap, narrowed down as you type; past
// a few rows the panel scrolls. Click one, or highlight it with ↓/↑ and press Enter, to add it.
// Enter (or a comma) with none highlighted adds what you typed, if core::validate_tag() accepts it. Backspace in the empty box removes the last tag.
// A tag that is too long is reported as you type, not only on Enter.
class TagInput : public QFrame {
    Q_OBJECT

public:
    explicit TagInput(QWidget* parent = nullptr);

    void setTags(const std::vector<std::string>& tags);
    std::vector<std::string> tags() const { return tags_; }
    void setKnownTags(const std::vector<std::string>& known);  // the "tag history"

    // Adds what is typed in the box, if anything. Returns false (and reports why) if it can't
    // be added; true if it was added or the box was empty.
    bool commitTyped();
    void focusInput();
    void clearAll();  // no tags, empty box, no suggestions

signals:
    void changed();  // a tag was added or removed
    // Why a tag can't be added, or empty = no problem. `shake`: it was refused on Enter (not
    // just noticed while typing), so the field shakes.
    void problem(const QString& message, bool shake);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;  // clicking the field focuses the box

private:
    bool addTag(const std::string& tag);  // false (and reports why) if it can't be added
    void rebuildPills();
    void relayout();  // places the pills and the box in rows, and sets this field's height
    void removeTag(int index);
    void checkTyped();  // as you type: too long?
    void setInvalid(bool invalid);
    void updateSuggestions();
    void layoutSuggestions();  // the pills in rows across the panel; the panel's height
    void placeSuggestions();
    void hideSuggestions();
    void setCurrent(int index);  // the pill ↓/↑ highlight (-1 = none: Enter adds what was typed)
    QString currentSuggestion() const;

    std::vector<std::string> tags_;
    std::vector<std::string> known_;
    QList<QWidget*> pills_;
    QLineEdit* input_ = nullptr;
    QScrollArea* suggestions_ = nullptr;     // floats over the form, under this field
    QWidget* suggestionContent_ = nullptr;   // holds the pills
    QList<QPushButton*> suggestionPills_;
    int current_ = -1;
};

}  // namespace vault::ui
