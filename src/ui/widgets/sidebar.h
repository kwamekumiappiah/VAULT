#pragma once

#include <QWidget>
#include <cstdint>
#include <vector>

#include "core/entry.h"
#include "core/vault_stats.h"

class QButtonGroup;
class QPushButton;
class QLabel;
class QTime;
class QScrollArea;
class QTimer;
class QVariantAnimation;
class QVBoxLayout;

namespace vault::ui {

class NavItem;
class StatusCard;

// Which filter row is selected in the sidebar.
struct SidebarSelection {
    enum class Kind { AllItems, Favorites, Category, Uncategorized, Generator, Settings, Security };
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
class FoldBox;          // clips the category section while it folds (sidebar.cpp)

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
    // Selects this filter (e.g. a category) and signals selectionChanged().
    void select(const SidebarSelection& selection);

    void setUnlockedAt(const QTime& time);
    void setAutoLock(bool enabled, int secondsLeft, double fractionLeft, bool warning);  // the status card

    // Clear-on-lock rule: removes the categories and every count.
    void clear();

signals:
    void selectionChanged(const vault::ui::SidebarSelection& selection);
    void addCategoryRequested();
    void renameCategoryRequested(qlonglong categoryId);
    void deleteCategoryRequested(qlonglong categoryId);
    // Move a category to `position` (0 = top) among the categories: by drag and drop,
    // "Move up"/"Move down" in its menu, or Alt+Up / Alt+Down.
    void moveCategoryRequested(qlonglong categoryId, int position);
    void lockRequested();
    void quitRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    // A dragged category can be held anywhere over the sidebar: over the list it shows where it
    // will land; at or beyond the list's top or bottom edge, the list scrolls.
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void choose(const SidebarSelection& selection);  // a row was clicked
    void checkRowFor(const SidebarSelection& selection);
    void setCategoriesExpanded(bool expanded, bool animate = true);  // folds/unfolds the section
    void setChevronAngle(qreal degrees);  // 0 = pointing down (open), -90 = pointing right
    void removeCategoryItems();
    void showCategoryMenu(NavItem* item, qlonglong categoryId, const QPoint& pos);
    void moveFocus(QWidget* from, int step);  // Up/Down between rows
    void updateCategoryHeight();              // the category list's scroll area fits its rows
    int categoryPosition(qlonglong categoryId) const;  // its row's index, or -1
    void requestMove(qlonglong categoryId, int position, Qt::FocusReason focus);
    void startCategoryDrag(QWidget* item, qlonglong categoryId);
    int dropPositionAt(const QPoint& posInBox) const;  // insertion index for a drop at that point
    int dropPositionForSidebarPoint(const QPoint& posInSidebar) const;  // same, from anywhere on the sidebar
    void trackDrag(const QPoint& posInSidebar);  // drop line + scrolling speed for the mouse there
    void showDropLine(int position);  // -1 hides it
    void autoScrollDuringDrag();
    void scheduleScrollingUpdate();           // run updateCategoryHeight() once things settle

    QButtonGroup* filters_ = nullptr;
    NavItem* allItems_ = nullptr;
    NavItem* favorites_ = nullptr;
    NavItem* uncategorized_ = nullptr;
    NavItem* generator_ = nullptr;  // the Password Generator page
    NavItem* settings_ = nullptr;   // the Settings page
    NavItem* security_ = nullptr;   // the Security page (R4)
    QPushButton* vaultPage_ = nullptr;  // "Vault": highlighted while a vault filter is chosen
    QWidget* categoryHeader_ = nullptr;
    QWidget* newCategory_ = nullptr;  // the "Create new category" row
    QLabel* chevron_ = nullptr;
    QWidget* categoryBox_ = nullptr;  // holds the category rows (inside categoryScroll_)
    QScrollArea* categoryScroll_ = nullptr;  // only the category rows scroll; hidden when collapsed
    QVBoxLayout* categoryLayout_ = nullptr;
    QVBoxLayout* navLayout_ = nullptr;
    QWidget* header_ = nullptr;
    FoldBox* categorySection_ = nullptr;     // the category list + "Create new category"; folds away
    QVariantAnimation* sectionAnimation_ = nullptr;
    QVariantAnimation* chevronAnimation_ = nullptr;
    qreal chevronAngle_ = 0;
    bool sectionAnimating_ = false;          // hold off layout decisions until it has finished
    bool animateNextRebuild_ = false;        // the next setData() comes from a move: slide the rows              // logo, VAULT, "Password Manager"; hides in short windows
    QScrollArea* navScroll_ = nullptr;       // the whole column; scrolls only if the window is very short
    GutterScrollBar* gutter_ = nullptr;      // shows whichever of the two is scrolling
    bool scrollUpdatePending_ = false;
    StatusCard* status_ = nullptr;
    std::vector<std::pair<NavItem*, qlonglong>> categoryItems_;
    SidebarSelection selection_;
    bool categoriesExpanded_ = true;
    int menuKeyChoice_ = 0;  // F2 or Delete pressed while a category menu was open

    // Reordering by drag and drop
    QWidget* dropLine_ = nullptr;      // thin blue line where a dragged category will land
    QTimer* dragScrollTimer_ = nullptr;
    int dragScrollStep_ = 0;           // pixels per tick; 0 = not scrolling
    QPoint pressPos_;                  // where the mouse went down on a category row
    qlonglong pressedId_ = 0;          // that row's category (0 = none)
    int pendingDrop_ = -1;             // where the dragged category was dropped (-1 = cancelled)
    qlonglong refocusId_ = 0;          // after a move: give this category's new row the focus
    Qt::FocusReason refocusReason_ = Qt::OtherFocusReason;
};

}  // namespace vault::ui
