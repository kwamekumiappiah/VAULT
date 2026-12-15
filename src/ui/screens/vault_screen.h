#pragma once

#include <QModelIndex>
#include <QWidget>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/entry.h"
#include "core/entry_filter.h"

class QLabel;
class QLineEdit;
class QListView;
class QListWidget;
class QStackedWidget;

namespace vault::ui {

class EntryDetail;
class EntryListModel;

// The unlocked vault: sidebar (All items + categories) | searchable list | detail.
class VaultScreen : public QWidget {
    Q_OBJECT

public:
    explicit VaultScreen(QWidget* parent = nullptr);

    // Shows these categories and entries (demo data until M16).
    void loadVault(std::vector<core::Category> categories, std::vector<core::Entry> entries);

    // Clear-on-lock rule: removes all vault data from this screen's widgets.
    void clearSensitiveData();

signals:
    void lockRequested();

private slots:
    void onCategoryRowChanged(int row);
    void onSearchTextChanged(const QString& text);
    void onCurrentEntryChanged(const QModelIndex& current);

private:
    void applyFilter();
    QString categoryName(std::optional<std::int64_t> id) const;

    QListWidget* sidebar_ = nullptr;
    QLineEdit* search_ = nullptr;
    QStackedWidget* listStack_ = nullptr;
    QListView* list_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    EntryDetail* detail_ = nullptr;
    EntryListModel* model_ = nullptr;

    std::vector<core::Category> categories_;
    core::EntryFilter filter_;
};

}  // namespace vault::ui
