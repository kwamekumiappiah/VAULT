#pragma once

#include <QString>
#include <QWidget>
#include <cstdint>
#include <vector>

#include "core/entry.h"

class QButtonGroup;
class QFrame;
class QHBoxLayout;
class QLabel;
class QPlainTextEdit;
class QPropertyAnimation;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVariantAnimation;

namespace vault::ui {

class FooterDates;  // the footer's "Created: … | Updated: …" (entry_detail.cpp)

class CountdownBar;
class ItemBanner;
class EntryIconLabel;
class DetailWelcome;
class SecurityTab;
class ActivityTab;

// The selected entry, like docs/design/reference/vault-main.png:
// - a header card: monogram, title (cut with "…" and a tooltip if too long), description and
//   actions (favourite, edit, delete);
// - tabs: Details (website, username, password, category, tags), Security, Activity, Notes;
// - a footer with when it was created and last changed.
// It never fetches or keeps the password itself: it shows a mask until revealPassword() is
// called, and hides it again after 30 seconds (a small bar shows the time left), on
// hidePassword(), on showing another entry or on clear().
class EntryDetail : public QWidget {
    Q_OBJECT

public:
    explicit EntryDetail(QWidget* parent = nullptr);

    // Shows `entry`. If it is the entry already shown (e.g. after its favourite mark or
    // "last used" time changed), the fields are refreshed in place: a revealed password
    // stays revealed and nothing fades.
    void showEntry(const core::Entry& entry, const QString& categoryName, const QString& categoryIcon);
    void clear();  // empties every field, hides a revealed password, shows "select an item"

    std::int64_t shownId() const { return shownId_; }  // 0 = none
    DetailWelcome* welcome() const { return welcome_; }  // shown while no item is chosen
    SecurityTab* securityTab() const { return security_; }  // D1: filled by the vault screen
    ActivityTab* activityTab() const { return activity_; }

    void revealPassword(const QString& password);  // shows it for the Settings time, then hides it again
    void setRevealSeconds(int seconds);  // Settings: 10, 30 or 60 s; 0 = until hidden by hand (or lock)
    void hidePassword();

signals:
    void copyUsernameRequested();
    void copyPasswordRequested();
    void copyUrlRequested();
    void openUrlRequested();
    void revealPasswordRequested();
    void favoriteToggleRequested();
    void editRequested();
    void deleteRequested();
    void addTagRequested();  // "+ Add tag": opens the editor at the tags

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;  // back from the editor: fit the title to its real width

private:
    void placeBanner();  // the banner's place: the card's top, down past the header
    void showTab(int index, bool animate);
    void moveUnderline(bool animate);
    void setFavorite(bool favorite, bool animate);
    void setTags(const std::vector<std::string>& tags);
    void fitTitle();  // the title, cut with "…" to the room it has (the full one in a tooltip)
    static void flashCopied(QToolButton* button);

    std::int64_t shownId_ = 0;
    QStackedWidget* stack_ = nullptr;   // "select an item" or the entry
    DetailWelcome* welcome_ = nullptr;
    QWidget* content_ = nullptr;

    // Header
    QFrame* header_ = nullptr;        // logo, title and buttons, on the banner
    ItemBanner* banner_ = nullptr;    // across the card's top, behind the header (W3)
    EntryIconLabel* monogram_ = nullptr;
    QLabel* title_ = nullptr;
    QString fullTitle_;
    QLabel* subtitle_ = nullptr;
    QToolButton* favorite_ = nullptr;
    QVariantAnimation* favoritePop_ = nullptr;
    bool isFavorite_ = false;

    // Tabs
    QButtonGroup* tabs_ = nullptr;
    QWidget* tabBar_ = nullptr;
    QWidget* underline_ = nullptr;
    QPropertyAnimation* underlineSlide_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    // Details tab
    QLabel* url_ = nullptr;
    QLabel* username_ = nullptr;
    QLabel* password_ = nullptr;
    QFrame* categoryChip_ = nullptr;
    QLabel* categoryIcon_ = nullptr;
    QLabel* categoryName_ = nullptr;
    QLabel* noCategory_ = nullptr;
    QWidget* tagBox_ = nullptr;
    QHBoxLayout* tagLayout_ = nullptr;
    QToolButton* openUrl_ = nullptr;
    QToolButton* copyUrl_ = nullptr;
    QToolButton* copyUsername_ = nullptr;
    QToolButton* copyPassword_ = nullptr;
    QToolButton* showPassword_ = nullptr;
    CountdownBar* revealBar_ = nullptr;              // time left before the password hides
    QPropertyAnimation* revealAnimation_ = nullptr;  // drains revealBar_; hides when finished

    // Security, Activity and Notes tabs, footer
    SecurityTab* security_ = nullptr;  // D1
    ActivityTab* activity_ = nullptr;  // D1
    QPlainTextEdit* notes_ = nullptr;  // read-only: wraps every line, scrolls when long
    FooterDates* footer_ = nullptr;

    bool hasPassword_ = false;
    bool revealed_ = false;
    int revealMs_ = 30'000;  // 0 = no time limit
};

}  // namespace vault::ui
