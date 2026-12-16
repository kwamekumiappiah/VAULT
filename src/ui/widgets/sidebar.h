#pragma once

#include <QWidget>
#include <cstdint>
#include <vector>

#include "core/entry.h"
#include "core/vault_stats.h"

class QButtonGroup;
class QLabel;
class QTime;
class QScrollArea;
class QVBoxLayout;

namespace vault::ui {

class NavItem;
class StatusCard;

// Which filter row is selected in the sidebar.
struct SidebarSelection {
    enum class Kind { AllItems, Favorites, Category, Uncategorized };
    Kind kind = Kind::AllItems;
    qlonglong categoryId = 0;  // only used when kind == Category
};

// VAULT's left column, laid out like docs/design/reference/vault-main.png:
// logo, the Vault page, the filters (All Items, Favorites, collapsible Categories with
// their own create / rename / delete, Uncategorized when needed), the pages that come
// later (disabled for now) and the status card. Exactly one filter is selected at a time.
// Keyboard: Tab into it, Up/Down to move between rows, Enter or Space to choose;
// on a category, F2 renames and Delete deletes (also via its ⋯ button or right-click).
class GutterScrollBar;  // the sidebar's one scrollbar (sidebar.cpp)

class Sidebar : public QWidget {
    Q_OBJECT

public:
    explicit Sidebar(QWidget* parent = nullptr);

    // Fills the category rows and every count. Keeps the current selection if it still
    // exists, otherwise selects All Items. Doesn't signal: read selection() afterwards.
    void setData(const std::vector<core::Category>& categories, const core::VaultCounts& counts);

    SidebarSelection selection() const { return selection_; }

    // Selects All Items and signals selectionChanged() if that changed anything.
    void selectAllItems();

    void setUnlockedAt(const QTime& time);

    // Clear-on-lock rule: removes the categories and every count.
    void clear();

signals:
    void selectionChanged(const vault::ui::SidebarSelection& selection);
    void addCategoryRequested();
    void renameCategoryRequested(qlonglong categoryId);
    void deleteCategoryRequested(qlonglong categoryId);
    void lockRequested();
    void quitRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void choose(const SidebarSelection& selection);  // a row was clicked
    void checkRowFor(const SidebarSelection& selection);
    void setCategoriesExpanded(bool expanded);
    void removeCategoryItems();
    void showCategoryMenu(NavItem* item, qlonglong categoryId, const QPoint& pos);
    void moveFocus(QWidget* from, int step);  // Up/Down between rows
    void updateCategoryHeight();              // the category list's scroll area fits its rows
    void scheduleScrollingUpdate();           // run updateCategoryHeight() once things settle

    QButtonGroup* filters_ = nullptr;
    NavItem* allItems_ = nullptr;
    NavItem* favorites_ = nullptr;
    NavItem* uncategorized_ = nullptr;
    QWidget* categoryHeader_ = nullptr;
    QWidget* newCategory_ = nullptr;  // the "Create new category" row
    QLabel* chevron_ = nullptr;
    QWidget* categoryBox_ = nullptr;  // holds the category rows (inside categoryScroll_)
    QScrollArea* categoryScroll_ = nullptr;  // only the category rows scroll; hidden when collapsed
    QVBoxLayout* categoryLayout_ = nullptr;
    QVBoxLayout* navLayout_ = nullptr;
    QWidget* header_ = nullptr;              // logo, VAULT, "Password Manager"; hides in short windows
    QScrollArea* navScroll_ = nullptr;       // the whole column; scrolls only if the window is very short
    GutterScrollBar* gutter_ = nullptr;      // shows whichever of the two is scrolling
    bool scrollUpdatePending_ = false;
    StatusCard* status_ = nullptr;
    std::vector<std::pair<NavItem*, qlonglong>> categoryItems_;
    SidebarSelection selection_;
    bool categoriesExpanded_ = true;
    int menuKeyChoice_ = 0;  // F2 or Delete pressed while a category menu was open
};

}  // namespace vault::ui
