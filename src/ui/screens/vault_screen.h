#pragma once

#include <QModelIndex>
#include <QStringList>
#include <QWidget>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/entry.h"
#include "core/entry_edit.h"
#include "core/entry_filter.h"
#include "core/entry_list.h"
#include "core/crypto.h"
#include "core/settings.h"
#include "core/vault_audit.h"
#include "core/vault_session.h"
#include "ui/widgets/command_palette.h"
#include "ui/widgets/filter_bar.h"  // FilterBar::Chip: a slot parameter
#include "ui/widgets/sidebar.h"  // SidebarSelection: MOC needs the full type for a slot parameter

class QAction;
class QFrame;
class QHBoxLayout;
class QButtonGroup;
class QPropertyAnimation;
class QTimer;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListView;
class QMenu;
class QPushButton;
class QStackedWidget;
class QToolButton;

namespace vault::ui {

class EntryDetail;
class GeneratorPage;
class SettingsPage;
class FilterDropdown;
class SearchOptions;
class EntryEditor;
class EntryListModel;

// The unlocked vault, laid out like docs/design/reference/vault-main.png:
// sidebar | header + (list card, detail card) | dashboard column.
// The list card has tabs (All Items / Favorites / Recent), search, sort and filter menus,
// the entries drawn as cards, and a "Showing N of M items" footer.
class VaultScreen : public QWidget {
    Q_OBJECT

public:
    explicit VaultScreen(QWidget* parent = nullptr);

    // The sidebar is created and wired here, but AppWindow places it in the window, to the
    // left of the top bar, so it can reach up level with the search box.
    Sidebar* sidebar() const { return sidebar_; }

    // Shows this vault and edits it in place (category changes). The data stays owned by
    // the caller and must outlive the screen's use of it (until clearSensitiveData()).
    // Shows the unlocked vault. `vault` is the screen's working copy (what the list shows);
    // every change is made there and then saved through `session`, the open vault file.
    void loadVault(core::VaultData* vault, core::VaultSession* session);

    // The vault's recovery key was set up, replaced or removed (R6): Settings and the Security
    // Center show it again.
    void recoveryKeyChanged();

    // Clear-on-lock rule: removes all vault data from this screen's widgets.
    void clearSensitiveData();

    // Puts the keyboard focus on the item list (after unlocking), so the arrow keys work at once
    // and no tab or button starts with a focus ring.
    void focusList();

    // Hides a revealed password (used when VAULT stops being the active app).
    void hideRevealedPassword();

    // The command palette's lines for `text` (Ctrl+K): the best matching items (at most 8),
    // then the matching actions. Each line knows what choosing it does.
    std::vector<PaletteEntry> paletteEntries(const QString& text);

    // The main glass panels (list, detail and dashboard cards), for the window to glow around.
    QList<QWidget*> glassPanels() const;
    // Where the banner goes (this screen's coordinates): across the "My Vault" strip, from the
    // list card's left to the right edge, reaching a little behind the cards' tops.
    QRect bannerArea() const;

public slots:
    // Search from the title bar (Ctrl+K): searches the whole vault (switches to All items).
    void setGlobalSearch(const QString& text);
    // Puts the last deleted item back where it was (the toast's Undo, or Ctrl+Z).
    void undoDelete();

signals:
    void bannerAreaChanged();  // the layout moved: the window re-places the banner
    void lockRequested();
    void changeMasterPasswordRequested();  // the Security Center's Quick Action
    void recoveryKeyRequested();           // Set Up / Replace Recovery Key (R6)
    void quitRequested();  // lock and close VAULT (sidebar power button)
    // Asks the app to copy `text`. `sensitive` = start the clipboard-clear countdown.
    // `what` is a non-secret name for messages, e.g. "Username".
    void copyRequested(const QString& text, bool sensitive, const QString& what);
    // A short message for the toast, e.g. after deleting a category.
    void notify(const QString& message);
    // An item was deleted: the toast offers Undo for durationMs.
    void undoOffered(const QString& message, int durationMs);
    void undoClosed();  // the offer is over (used, timed out or locked): the toast hides its button

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void applySelection(const vault::ui::SidebarSelection& selection);
    void addCategory();
    void renameCategory(qlonglong categoryId);
    void deleteCategory(qlonglong categoryId);
    void moveCategory(qlonglong categoryId, int position);
    void onSearchTextChanged(const QString& text);
    // Recent searches (in memory only, cleared on lock), shown under an empty search box.
    void rememberSearch();
    void showSearchHistory();
    void openSearchOptions();  // the panel with a field for every filter
    void hideSearchHistory();
    // The filter chips under the search box (Gmail-style). They only read and write the search
    // text, which is the one place filters live.
    void openFilterChip(vault::ui::FilterBar::Chip which);   // a dropdown, or Favorites on/off
    void clearFilterChip(vault::ui::FilterBar::Chip which);  // its ×
    void onEntrySelectionChanged();  // the chosen (blue) row changed: show it in the detail
    void toggleFavorite(qlonglong entryId);
    void showRowMenu(qlonglong entryId, const QPoint& globalPos);

private:
    // How the list is narrowed down and ordered changed: rebuild it. `fade` = the rows
    // cross-fade (tab, sort, filter and sidebar changes; not while typing a search).
    void applyFilter(bool fade = true);
    void refreshVault();     // after a change: sidebar counts, list and filter
    void requestSiteIcons(); // W2: asks for the icons of sites not asked yet (only while switched on)
    void reloadEntries();    // the entries changed (favourite, last used): list + detail, same selection
    void updateListChrome(); // tab counts, filter chips, footer, empty message
    void refreshListTabs();  // the chosen tab's pill look (text colour, icon colour, glow)
    // Narrow list card: the tabs step down until they fit, never overlapping: first without
    // icons, then without counts, then the tabs not chosen show only their icon.
    void fitListTabs();
    void placeSearchExtras();  // the search icon and the "Ctrl + F" key-cap inside the search box
    void fitListToWholeRows();  // the list fills the room down to the footer
    core::EntryFilter currentFilter() const;
    void syncFilterChips();                 // the chips show what the search text filters by
    void applyChipValues(vault::ui::FilterBar::Chip which, const QStringList& values);  // a dropdown tick
    void setSearchText(const QString& text);  // a chip changed the filters: the list follows
    void selectEntry(std::int64_t id);  // keeps the selection on this entry if it is listed

    // --- Rearranging items ("My order") ---
    // Items can be rearranged unless the Recent tab is showing (it is always newest first).
    bool canRearrange(QString* why = nullptr) const;
    // Moves the entry to the gap before row `gap` (= row count: after the last row) of the
    // list as shown. Another sort is first turned into "My order", keeping what you see.
    // The rows then slide; the moved one travels from `from` (viewport point) or from its old
    // row. Returns false if nothing moved.
    bool moveToGap(qlonglong id, int gap, std::optional<QPoint> from = std::nullopt);
    void setSortOrder(core::SortOrder order);  // also ticks it in the sort menu
    void startDrag();
    void updateDrag(const QPoint& pos);
    void finishDrag(bool drop);
    void moveTabHighlight(bool animate);  // the chosen tab's blue pill slides to it
    // Arrow keys, Home/End and Page Up/Down move the keyboard cursor (an outline) without
    // choosing a row; Enter or Space chooses the row under it. Returns true if handled.
    bool handleListKey(QKeyEvent* event);

    // --- Adding and editing items (M8) ---
    // The editor replaces the item's details in the detail card. While it has unsaved changes,
    // anything that would close it (another row, New item, Esc) asks first.
    void startNewItem();
    void startNewItemWith(const QString& password);  // "Save to Vault" on the generator page
    // "Update an existing item": choose an item, then edit it with this password filled in.
    void updateItemWith(const QString& password);
    enum class Page { Vault, Generator, Settings, Security };
    void showPage(Page page);
    std::optional<std::int64_t> defaultCategoryIfAny() const;  // Settings' default, if it still exists  // the generator or settings page in place of the vault's columns
    void showGenerator(bool show) { showPage(show ? Page::Generator : Page::Vault); }
    // 🎲 → More options… in the editor: the full generator for the credential being edited. The
    // editor stays open (hidden) with everything typed; Use Password or Back returns to it.
    void openGeneratorForEditor();
    void returnToEditor(const QString& password);  // empty: back without a new password
    void editEntry(std::int64_t id, bool atTags = false);
    // Asks first (a 5 s countdown that can be cancelled), then deletes and offers Undo.
    void deleteEntry(std::int64_t id);
    void forgetUndo();  // drops the deleted item for good (the Undo time is over, or locked)
    // Saving through the session. On a failure the change is undone on screen (the working copy
    // is reloaded from the session, which never changes on a failed save) and a message says so.
    bool saved(const core::session::Status& status);
    void resyncFromSession();       // working copy = what the vault file holds (minus a pending delete)
    bool saveCredential(std::int64_t id, std::optional<std::string_view> password, std::size_t position = 0);
    void saveCredentialOrder();
    void saveCategoryOrder();
    void savePresets();
    std::optional<std::string> passwordOf(std::int64_t id);  // decrypted on demand; caller wipes it
    // Several at once (X1).
    std::vector<std::int64_t> selectedIds() const;  // the chosen rows, in the list's order
    void selectIds(const std::vector<std::int64_t>& ids);  // those still shown; the panel follows
    void showSelection(const std::vector<std::int64_t>& ids);
    void deleteSelected();
    void moveSelected(std::optional<std::int64_t> category);
    void favoriteSelected(bool favorite);
    class SelectionPanel* selectionPanel_ = nullptr;
    void saveEditor();
    void cancelEditor(bool byEscape);
    void openEditor();   // shows the editor (it fades in over the details)
    void closeEditor();  // empties the editor and shows the details again
    // True if it's fine to leave the editor: it isn't open, has no changes, or you chose to
    // discard them (then it is closed). False: you chose to keep editing.
    bool confirmLeaveEditor();
    // Makes sure the entry is in the list (switching to All Items if the view hides it), selects
    // it and, if `inserted`, lets it fade in with a blue glow while the rows below slide down.
    void showSavedEntry(std::int64_t id, bool inserted);
    void updateWelcome();  // the panel shown while no item is chosen
    // Shows everything (All Items) narrowed down only by this search text, e.g. "tag:Streaming"
    // or "no:password": used by the welcome panel's tags and "Needs attention" rows.
    void showOnly(const std::string& filterText);

    // Copy / reveal / open for the entry with this id; each one counts as "using" it.
    void copyField(std::int64_t id, const char* field);
    void revealPassword(std::int64_t id);
    void openWebsite(std::int64_t id);
    // `use`: the activity event (D1); none for a use that isn't one (copying the website).
    void markUsed(std::int64_t id, std::optional<core::history::EventKind> use);
    // D1: the detail's Security and Activity tabs for `entry` (`animate`: newly chosen).
    void showSecurityTab(const core::Entry& entry, bool animate);
    void showActivityTab(const core::Entry& entry, bool animate);
    // Decrypts previous password `index` of credential `id` to show it, or to copy it.
    void revealOldPassword(std::int64_t id, std::size_t index, bool copy);
    void clearHistory(std::int64_t id);  // asks first

    const core::Category* findCategory(std::int64_t id) const;
    const core::Entry* findEntry(std::int64_t id) const;
    QString categoryName(std::optional<std::int64_t> id) const;
    QString categoryIcon(std::optional<std::int64_t> id) const;

    Sidebar* sidebar_ = nullptr;  // shown by AppWindow, beside the top bar (see app_window.cpp)
    QLineEdit* search_ = nullptr;
    QFrame* searchHistory_ = nullptr;  // floats under the search box
    FilterBar* filterBar_ = nullptr;           // the chips row under the search box
    FilterDropdown* filterDropdown_ = nullptr; // made on first use (a child of the window)
    FilterBar::Chip openChip_ = FilterBar::Tags;  // whose dropdown is open
    QString chipState_;                        // what the chips showed last (they cross-fade on change)
    QStringList recentSearches_;       // newest first, at most kRecentSearches
    QButtonGroup* listTabs_ = nullptr;
    struct ListTabParts {
        QPushButton* button = nullptr;
        QLabel* icon = nullptr;
        QLabel* text = nullptr;
        QLabel* badge = nullptr;  // the count (none for Recent)
        const char* iconName = "";
    };
    std::vector<ListTabParts> listTabParts_;
    QWidget* listTabBar_ = nullptr;
    QLabel* searchIcon_ = nullptr;
    QAction* optionsAction_ = nullptr;          // the sliders button at the search box's end
    SearchOptions* searchOptions_ = nullptr;    // Gmail-style "Search options" (made on first use)
    QWidget* listHolder_ = nullptr;  // holds the list; the list's height snaps to whole rows
    QToolButton* sortButton_ = nullptr;
    QList<QAction*> sortActions_;           // in the order of core::SortOrder
    QWidget* tabHighlight_ = nullptr;      // the blue pill behind the chosen tab
    QPropertyAnimation* tabSlide_ = nullptr;
    class EntryRowDelegate* rowDelegate_ = nullptr;

    // Dragging a row to rearrange
    qlonglong pressId_ = 0;   // row the left button went down on (not on its star or "...")
    QPoint pressPos_;
    bool dragging_ = false;
    QLabel* dragGhost_ = nullptr;   // the row's picture, following the mouse
    int dragGrabY_ = 0;             // where in the row it was picked up
    int dropGap_ = -1;
    QPoint lastDragPos_;
    QTimer* dragScroll_ = nullptr;  // scrolls while the mouse is near the list's top or bottom
    // The last deleted item, kept only while Undo is offered (a few seconds), and never past a lock.
    std::vector<core::RemovedEntry> pendingUndo_;  // the last delete (one or several), until Undo time is over
    QTimer* undoTimer_ = nullptr;
    QLabel* footer_ = nullptr;
    QStackedWidget* listStack_ = nullptr;
    QListView* list_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    EntryDetail* detail_ = nullptr;
    QStackedWidget* detailStack_ = nullptr;  // the details, or the editor
    EntryEditor* editor_ = nullptr;
    SidebarSelection pickReturnTo_;  // where the vault was when the full generator was opened
    bool handOver_ = false;  // the editor holds a password from the generator (Save to Vault)
    bool editorOpen_ = false;
    std::int64_t editingId_ = 0;        // the item being edited; 0 = a new item
    std::int64_t editorAnchorId_ = 0;   // the row chosen when the editor opened (reselecting it is fine)
    QToolButton* newButton_ = nullptr;
    QHBoxLayout* tabRowLayout_ = nullptr;     // the tabs' row (sort and + sit at its end ...)
    QHBoxLayout* searchRowLayout_ = nullptr;  // ... or here beside the search box, when the card is narrow
    bool toolsInSearchRow_ = false;
    EntryListModel* model_ = nullptr;
    QWidget* dashboard_ = nullptr;
    QStackedWidget* pages_ = nullptr;   // the vault's columns | the generator page
    QWidget* vaultPage_ = nullptr;
    GeneratorPage* generator_ = nullptr;
    SettingsPage* settings_ = nullptr;
    std::optional<std::int64_t> defaultCategory_;  // from Settings: where new credentials start
    bool rememberSearches_ = true;                  // from Settings
    std::optional<core::Settings> applied_;         // the last settings applied (to see what changed)

public:
    GeneratorPage* generatorPage() const { return generator_; }  // for the clipboard status
    SettingsPage* settingsPage() const { return settings_; }      // the app reads its changes
    // Settings that the vault's parts follow: the default category, how long a revealed password
    // shows, whether searches are remembered, Recent Generations and the generator's defaults.
    void applySettings(const core::Settings& settings);
    // The master password's strength level, scored at unlock (nothing else about it is kept).
    void setMasterStrength(std::optional<core::Strength> strength);

private:
    QLabel* pageTitle_ = nullptr;
    QLabel* pageSubtitle_ = nullptr;
    QWidget* clock_ = nullptr;         // date and time above the dashboard column
    QLabel* clockDate_ = nullptr;
    QLabel* clockTime_ = nullptr;
    QFrame* listCard_ = nullptr;
    QFrame* detailCard_ = nullptr;
    QList<QWidget*> dashboardCards_;

    // --- Vault health (R4) ---
    // After unlock each password is decrypted once, scored and fingerprinted, then wiped; only
    // the PasswordCheck stays (see core/vault_audit.h). A few per step, so the window never stalls.
    void startAudit();
    void auditStep();
    void updateHealth();                        // queue what changed, then refresh the cards and page
    void openSecurity();                        // the Security Center (R5)
    void showSecurityState();
    // The score shown (core::overall_score): at most 99 while any check or credential needs a look.
    [[nodiscard]] std::optional<int> overallScore() const;                   // the Security Center shows report_ and the settings
    // Review (Security Center, Insights): All Items, narrowed down by this search, e.g. "is:weak".
    void review(const QString& filter);
    class VaultHealthCard* healthCard_ = nullptr;
    class QuickActionsCard* quickCard_ = nullptr;
    class InsightsCard* insightsCard_ = nullptr;
    class SecurityPage* security_ = nullptr;
    core::crypto::SecureKey auditKey_;          // random per unlock, wiped on lock
    std::unordered_map<std::int64_t, core::PasswordCheck> checks_;
    std::unordered_map<std::int64_t, std::int64_t> checkedDate_;  // password_changed_at when checked
    std::unordered_set<std::int64_t> unreadable_;  // R5: passwords that could not be decrypted
    // R5: what the check found (credential ids only), for the search's is:weak / is:fair / is:reused.
    std::shared_ptr<const core::PasswordFlags> passwordFlags_;
    std::vector<std::int64_t> auditQueue_;
    class QTimer* auditTimer_ = nullptr;
    core::AuditReport report_;
    std::optional<core::Strength> masterStrength_;
    int autoLockMinutes_ = 0;
    void updateClock();

    core::VaultData* vault_ = nullptr;      // not owned; nullptr while locked
    core::VaultSession* session_ = nullptr;  // not owned; the open vault file
    core::EntryFilter sidebarFilter_;   // from the sidebar (category, Favorites, Uncategorized) and search
    core::ListTab tab_ = core::ListTab::All;
    core::SortOrder sort_ = core::SortOrder::Custom;  // "My order"
};

}  // namespace vault::ui
