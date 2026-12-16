#pragma once

#include <QModelIndex>
#include <QWidget>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/entry.h"
#include "core/entry_filter.h"
#include "ui/widgets/sidebar.h"  // SidebarSelection: MOC needs the full type for a slot parameter

class QLabel;
class QLineEdit;
class QListView;
class QStackedWidget;

namespace vault::ui {

class EntryDetail;
class EntryListModel;

// The unlocked vault, laid out like docs/design/reference/vault-main.png:
// sidebar | header + (list card, detail card) | dashboard column.
class VaultScreen : public QWidget {
    Q_OBJECT

public:
    explicit VaultScreen(QWidget* parent = nullptr);

    // Shows this vault and edits it in place (category changes). The data stays owned by
    // the caller and must outlive the screen's use of it (until clearSensitiveData()).
    void loadVault(core::VaultData* vault);

    // Clear-on-lock rule: removes all vault data from this screen's widgets.
    void clearSensitiveData();

    // Hides a revealed password (used when VAULT stops being the active app).
    void hideRevealedPassword();

public slots:
    // Search from the title bar (Ctrl+K): searches the whole vault (switches to All items).
    void setGlobalSearch(const QString& text);

signals:
    void lockRequested();
    void quitRequested();  // lock and close VAULT (sidebar power button)
    // Asks the app to copy `text`. `sensitive` = start the clipboard-clear countdown.
    // `what` is a non-secret name for messages, e.g. "Username".
    void copyRequested(const QString& text, bool sensitive, const QString& what);

protected:
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void applySelection(const vault::ui::SidebarSelection& selection);
    void addCategory();
    void renameCategory(qlonglong categoryId);
    void deleteCategory(qlonglong categoryId);
    void onSearchTextChanged(const QString& text);
    void onCurrentEntryChanged(const QModelIndex& current);

private:
    void applyFilter();
    void refreshVault();  // after a change: sidebar counts, list and filter
    const core::Category* findCategory(std::int64_t id) const;
    const core::Entry* currentEntry() const;
    QString categoryName(std::optional<std::int64_t> id) const;

    Sidebar* sidebar_ = nullptr;
    QLineEdit* search_ = nullptr;
    QStackedWidget* listStack_ = nullptr;
    QListView* list_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    EntryDetail* detail_ = nullptr;
    EntryListModel* model_ = nullptr;
    QWidget* dashboard_ = nullptr;

    core::VaultData* vault_ = nullptr;  // not owned; nullptr while locked
    core::EntryFilter filter_;
};

}  // namespace vault::ui
