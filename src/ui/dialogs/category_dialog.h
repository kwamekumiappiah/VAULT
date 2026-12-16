#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "core/categories.h"
#include "ui/dialogs/dialog_frame.h"

class QButtonGroup;
class QGraphicsOpacityEffect;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVariantAnimation;
class QWidget;

namespace vault::ui {

// Dialog to create or edit a category: a name and an icon.
// - The preview shows the category as a real sidebar row (icon, name, count). Editing
//   shows the row as it is now ("Currently") above a live "After saving" row, so you
//   never lose track of what you're changing.
// - The icons are grouped into 8 pages of 80 (General, Money, Travel & places, ...).
//   The group chips jump straight to a group; the arrows step through them. Changing
//   page slides the grid in that direction.
// - "Search icons" shows matches from every group on one results page.
// - The name is checked as you type (by core::validate_category_name, passed in as
//   `validator`), and Save only works when the name is valid. Pressing Enter with a bad
//   name shakes the field and says why.
class CategoryDialog : public VaultDialog {
    Q_OBJECT

public:
    enum class Mode { Create, Edit };
    using Validator = std::function<core::NameProblem(const std::string&)>;

    // In Edit mode, `name` and `iconName` are the category's current values. `count` is
    // how many items are in it (0 for a new one), shown on the preview rows.
    CategoryDialog(Mode mode, const QString& name, const QString& iconName, std::size_t count,
                   Validator validator, QWidget* parent);

    QString name() const;                      // as typed (core cleans it when saving)
    QString iconName() const { return icon_; }  // the Lucide icon chosen

private:
    QListWidget* makeIconList();
    void chooseIcon(const QString& iconName, bool animate);  // remembers it and highlights it on every page
    void showPage(int index, bool animate);     // a group page (chips and arrows)
    void slidePages(int fromIndex, int toIndex); // the page-change animation
    void search(const QString& text);           // the icon search box
    void updateState();                         // name check, Save button, preview
    void rejectName();                          // Enter with a bad name: say why, shake the field
    void setPreviewIcon(const QString& iconName, bool animate);

    Validator validator_;
    QString icon_;
    QLineEdit* nameEdit_ = nullptr;
    QLabel* problem_ = nullptr;
    QGraphicsOpacityEffect* problemFade_ = nullptr;
    QVariantAnimation* problemAnimation_ = nullptr;
    bool insistOnName_ = false;                 // Enter was pressed on an empty name: say so
    QVariantAnimation* shake_ = nullptr;
    int shakeBaseX_ = 0;                        // where the name field sits when still

    QLabel* previewIcon_ = nullptr;
    QLabel* previewName_ = nullptr;
    QString previewIconName_;
    QWidget* morph_ = nullptr;                  // draws the preview icon changing (IconMorph)
    QVariantAnimation* previewMorph_ = nullptr;

    QStackedWidget* pages_ = nullptr;
    std::vector<QListWidget*> groupLists_;      // one per group page
    QListWidget* results_ = nullptr;            // the search results page
    QLabel* noResults_ = nullptr;
    QButtonGroup* chips_ = nullptr;             // one chip per group
    QLabel* pageTitle_ = nullptr;
    QToolButton* previousPage_ = nullptr;
    QToolButton* nextPage_ = nullptr;
    int currentPage_ = 0;
    bool searching_ = false;
    QWidget* slideBox_ = nullptr;               // covers the pages while they slide
    QLabel* slideStrip_ = nullptr;              // the old and new page side by side
    QVariantAnimation* slide_ = nullptr;

    QVariantAnimation* pop_ = nullptr;          // the chosen icon's "pop"
    QPushButton* saveButton_ = nullptr;
};

}  // namespace vault::ui
