#pragma once

#include <QString>
#include <QVector>
#include <QWidget>
#include <cstddef>
#include <cstdint>

class QGridLayout;
class QLabel;
class QPushButton;
class QTimer;

namespace vault::ui {

// One item in a "recently" list: what to show and which entry it opens.
struct WelcomeItem {
    std::int64_t id = 0;
    QString title;
    QString detail;  // "Used 5 min ago", "Edited yesterday"
    QString website;  // for its icon (W2)
    bool operator==(const WelcomeItem& other) const {
        return id == other.id && title == other.title && detail == other.detail && website == other.website;
    }
};

struct WelcomeTag {
    QString tag;
    std::size_t count = 0;
    bool operator==(const WelcomeTag& other) const { return tag == other.tag && count == other.count; }
};

// Everything the welcome panel shows. Real numbers from the vault only.
struct WelcomeData {
    std::size_t items = 0;
    std::size_t favorites = 0;
    std::size_t categories = 0;
    QVector<WelcomeItem> recentlyUsed;
    QVector<WelcomeItem> recentlyChanged;
    QVector<WelcomeTag> topTags;
    std::size_t withoutPassword = 0;
    std::size_t withoutWebsite = 0;
    std::size_t uncategorized = 0;
    bool operator==(const WelcomeData& o) const {
        return items == o.items && favorites == o.favorites && categories == o.categories
            && recentlyUsed == o.recentlyUsed && recentlyChanged == o.recentlyChanged && topTags == o.topTags
            && withoutPassword == o.withoutPassword && withoutWebsite == o.withoutWebsite
            && uncategorized == o.uncategorized;
    }
    bool operator!=(const WelcomeData& o) const { return !(*this == o); }
};

// What "Needs attention" can show.
enum class Attention { WithoutPassword, WithoutWebsite, Uncategorized };

// What the detail card shows while no item is chosen: a breathing shield, a heading, three
// tiles with real numbers, buttons for a new item and for search, then four sections
// (recently used, recently changed, popular tags, needs attention), each clickable, and the
// main keyboard shortcuts. It scrolls when the card is short. With an empty vault it only
// invites you to add the first item.
class DetailWelcome : public QWidget {
    Q_OBJECT

public:
    explicit DetailWelcome(QWidget* parent = nullptr);

    void setData(const WelcomeData& data);
    void clear();  // on lock: no names or numbers left behind

signals:
    void newItemRequested();
    void searchRequested();
    void itemRequested(qint64 id);
    void tagRequested(const QString& tag);
    void allTagsRequested();  // "+N more" in Popular tags
    void attentionRequested(vault::ui::Attention what);
    void refreshWanted();  // "5 min ago" gets old: asks for fresh data while shown

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void rebuildSections();
    void placeSections();
    QWidget* makeSection(const QString& iconName, const QString& title, QWidget* body);
    QWidget* makeItemList(const QVector<WelcomeItem>& items, const QString& emptyText);
    QWidget* makeTagCloud();
    QWidget* makeAttention();

    WelcomeData data_;
    QLabel* heading_ = nullptr;
    QLabel* text_ = nullptr;
    QWidget* stats_ = nullptr;
    QLabel* items_ = nullptr;
    QLabel* favorites_ = nullptr;
    QLabel* categories_ = nullptr;
    QLabel* itemsCaption_ = nullptr;
    QLabel* favoritesCaption_ = nullptr;
    QLabel* categoriesCaption_ = nullptr;
    QPushButton* search_ = nullptr;
    QWidget* content_ = nullptr;       // everything, inside a scroll area
    QWidget* sectionsHost_ = nullptr;  // the four sections, in two columns when there is room
    QGridLayout* sectionsGrid_ = nullptr;
    QVector<QWidget*> sections_;
    int columns_ = 0;
    QWidget* tips_ = nullptr;
    QTimer* refresh_ = nullptr;
};

}  // namespace vault::ui
