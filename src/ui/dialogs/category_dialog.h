#pragma once

#include <QDialog>
#include <functional>
#include <string>
#include <vector>

#include "core/categories.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QToolButton;

namespace vault::ui {

// Dialog to create or edit a category: a name and an icon.
// - Editing shows the category as it is now ("Currently") next to a live
//   "After saving" preview, so you never lose track of what you're changing.
// - The icons are grouped into 8 pages of 80 (General, Money, Travel & places, ...).
//   The arrows at the bottom change page; each page scrolls if it has many icons.
// - "Search icons" shows matches from every group on one results page.
// - The name is checked as you type (by core::validate_category_name, passed in as
//   `validator`), and Save only works when the name is valid.
class CategoryDialog : public QDialog {
    Q_OBJECT

public:
    enum class Mode { Create, Edit };
    using Validator = std::function<core::NameProblem(const std::string&)>;

    // In Edit mode, `name` and `iconName` are the category's current values.
    CategoryDialog(Mode mode, const QString& name, const QString& iconName,
                   Validator validator, QWidget* parent);

    QString name() const;                      // as typed (core cleans it when saving)
    QString iconName() const { return icon_; }  // the Lucide icon chosen

private:
    QListWidget* makeIconList();
    void chooseIcon(const QString& iconName);   // remembers it and highlights it on every page
    void showPage(int index);                   // a group page (the arrows)
    void search(const QString& text);           // the icon search box
    void updateState();                         // name check, Save button, preview

    Validator validator_;
    QString icon_;
    QLineEdit* nameEdit_ = nullptr;
    QLabel* problem_ = nullptr;
    QLabel* previewIcon_ = nullptr;
    QLabel* previewName_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    std::vector<QListWidget*> groupLists_;      // one per group page
    QListWidget* results_ = nullptr;            // the search results page
    QLabel* noResults_ = nullptr;
    QLabel* pageTitle_ = nullptr;
    QToolButton* previousPage_ = nullptr;
    QToolButton* nextPage_ = nullptr;
    int currentPage_ = 0;
    QPushButton* saveButton_ = nullptr;
};

}  // namespace vault::ui
