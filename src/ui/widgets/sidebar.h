#pragma once

#include <QWidget>
#include <cstdint>
#include <vector>

#include "core/entry.h"
#include "core/vault_stats.h"

class QButtonGroup;
class QLabel;
class QVBoxLayout;

namespace vault::ui {

class NavItem;

// VAULT's left column, laid out like docs/design/reference/vault-main.png:
// logo, the Vault page, the filters (All Items, Favorites, collapsible Categories),
// the pages that come later (disabled for now) and the status card.
// Exactly one filter is selected at a time.
class Sidebar : public QWidget {
    Q_OBJECT

public:
    explicit Sidebar(QWidget* parent = nullptr);

    // Fills the category list and every count badge. Selects All Items (without signalling).
    void setData(const std::vector<core::Category>& categories, const core::VaultCounts& counts);

    // Selects All Items and signals allItemsChosen() (used by the Ctrl+K vault search).
    void selectAllItems();

    // Clear-on-lock rule: removes the categories and every count.
    void clear();

signals:
    void allItemsChosen();
    void favoritesChosen();
    void categoryChosen(qlonglong categoryId);
    void lockRequested();
    void quitRequested();

private:
    void setCategoriesExpanded(bool expanded);
    void removeCategoryItems();

    QButtonGroup* filters_ = nullptr;
    NavItem* allItems_ = nullptr;
    NavItem* favorites_ = nullptr;
    QLabel* chevron_ = nullptr;
    QWidget* categoryBox_ = nullptr;      // holds the category rows; hidden when collapsed
    QVBoxLayout* categoryLayout_ = nullptr;
    std::vector<NavItem*> categoryItems_;
    bool categoriesExpanded_ = true;
};

}  // namespace vault::ui
