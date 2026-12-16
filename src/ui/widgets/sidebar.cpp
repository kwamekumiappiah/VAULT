#include "ui/widgets/sidebar.h"

#include <QButtonGroup>
#include <QColor>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/status_card.h"

namespace vault::ui {

namespace {

constexpr int kWidth = 270;
constexpr int kRowHeight = 40;
constexpr int kIconSize = 18;
constexpr int kCategoryIndent = 20;
constexpr int kBadgeHeight = 20;

// Re-applies the stylesheet after a property change (stylesheets read properties once).
void repolish(QWidget* widget) {
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

// Lucide icon for a category, falling back to "folder" for unknown names.
QString categoryIcon(const std::string& name) {
    const QString icon = QString::fromStdString(name);
    return QFile::exists(":/icons/" + icon + ".svg") ? icon : QString("folder");
}

}  // namespace

// One sidebar row: icon, label, and an optional count badge on the right.
// Checkable: the checked row is the selected filter.
class NavItem : public QPushButton {
public:
    NavItem(const QString& iconName, const QString& text, int indent, QWidget* parent)
        : QPushButton(parent), iconName_(iconName) {
        setObjectName("navItem");
        setCheckable(true);
        setFixedHeight(kRowHeight);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);  // reachable with Tab, but clicking doesn't leave a focus frame

        icon_ = new QLabel(this);
        text_ = new QLabel(text, this);
        text_->setObjectName("navText");
        badge_ = new QLabel(this);
        badge_->setObjectName("countBadge");
        badge_->setAlignment(Qt::AlignCenter);
        badge_->setFixedHeight(kBadgeHeight);  // a small pill, not the full row height
        badge_->hide();
        for (QLabel* label : {icon_, text_, badge_}) {
            label->setAttribute(Qt::WA_TransparentForMouseEvents);  // clicks go to the row
        }

        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(12 + indent, 0, 10, 0);
        layout->setSpacing(12);
        layout->addWidget(icon_);
        layout->addWidget(text_);
        layout->addStretch();
        layout->addWidget(badge_, 0, Qt::AlignVCenter);  // without this, a layout stretches it to the row's height

        connect(this, &QPushButton::toggled, this, [this] { refresh(); });
        refresh();
    }

    void setCount(std::size_t count) {
        badge_->setText(QString::number(count));
        badge_->show();
    }

    void clearCount() {
        badge_->clear();
        badge_->hide();
    }

protected:
    void changeEvent(QEvent* event) override {
        QPushButton::changeEvent(event);
        if (event->type() == QEvent::EnabledChange) {
            refresh();
        }
    }

private:
    // Colours follow the state: selected = primary accent, normal = secondary, disabled = greyed.
    void refresh() {
        const char* colour = !isEnabled() ? palette::kTextDisabled
                           : isChecked()  ? palette::kColorPrimary
                                          : palette::kTextSecondary;
        icon_->setPixmap(iconPixmap(iconName_, QColor(colour), kIconSize));
        for (QLabel* label : {text_, badge_}) {
            label->setProperty("active", isChecked());
            repolish(label);
        }
    }

    QString iconName_;
    QLabel* icon_ = nullptr;
    QLabel* text_ = nullptr;
    QLabel* badge_ = nullptr;
};

Sidebar::Sidebar(QWidget* parent) : QWidget(parent) {
    setObjectName("sidebarPanel");
    setAttribute(Qt::WA_StyledBackground);  // paint the stylesheet background
    setFixedWidth(kWidth);

    // --- Logo ---
    auto* logo = new QLabel(this);
    logo->setPixmap(iconPixmap("shield", QColor(palette::kColorPrimary), 48));
    logo->setAlignment(Qt::AlignCenter);
    auto* wordmark = new QLabel("VAULT", this);
    wordmark->setFont(wordmarkFont(18));
    wordmark->setAlignment(Qt::AlignCenter);
    auto* tagline = new QLabel("Password Manager", this);
    tagline->setObjectName("subtitle");
    tagline->setAlignment(Qt::AlignCenter);

    // --- Navigation (scrolls if the window is short) ---
    auto* content = new QWidget;
    content->setObjectName("navContent");
    auto* nav = new QVBoxLayout(content);
    nav->setContentsMargins(0, 0, 0, 0);
    nav->setSpacing(2);

    // "Vault": the page you are on. The only page until M11/M12, so always highlighted.
    auto* vaultPage = new QPushButton(content);
    vaultPage->setObjectName("navPage");
    vaultPage->setFixedHeight(44);
    vaultPage->setFocusPolicy(Qt::NoFocus);
    auto* vaultIcon = new QLabel(vaultPage);
    vaultIcon->setPixmap(iconPixmap("house", QColor(palette::kTextPrimary), kIconSize));
    auto* vaultText = new QLabel("Vault", vaultPage);
    vaultText->setObjectName("navPageText");
    for (QLabel* label : {vaultIcon, vaultText}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    auto* vaultLayout = new QHBoxLayout(vaultPage);
    vaultLayout->setContentsMargins(12, 0, 10, 0);
    vaultLayout->setSpacing(12);
    vaultLayout->addWidget(vaultIcon);
    vaultLayout->addWidget(vaultText);
    vaultLayout->addStretch();
    nav->addWidget(vaultPage);
    nav->addSpacing(8);

    // Filters: exactly one is selected (QButtonGroup makes checkable buttons exclusive).
    filters_ = new QButtonGroup(this);
    filters_->setExclusive(true);

    allItems_ = new NavItem("list", "All Items", 0, content);
    favorites_ = new NavItem("star", "Favorites", 0, content);
    filters_->addButton(allItems_);
    filters_->addButton(favorites_);
    nav->addWidget(allItems_);
    nav->addWidget(favorites_);

    // "Categories" heading: click to collapse or expand the rows under it.
    auto* header = new QPushButton(content);
    header->setObjectName("navHeader");
    header->setFixedHeight(kRowHeight);
    header->setCursor(Qt::PointingHandCursor);
    header->setFocusPolicy(Qt::TabFocus);
    auto* headerIcon = new QLabel(header);
    headerIcon->setPixmap(iconPixmap("layers", QColor(palette::kTextSecondary), kIconSize));
    auto* headerText = new QLabel("Categories", header);
    headerText->setObjectName("navText");
    chevron_ = new QLabel(header);
    for (QLabel* label : {headerIcon, headerText, chevron_}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(12, 0, 12, 0);
    headerLayout->setSpacing(12);
    headerLayout->addWidget(headerIcon);
    headerLayout->addWidget(headerText);
    headerLayout->addStretch();
    headerLayout->addWidget(chevron_);
    nav->addWidget(header);

    categoryBox_ = new QWidget(content);
    categoryLayout_ = new QVBoxLayout(categoryBox_);
    categoryLayout_->setContentsMargins(0, 0, 0, 0);
    categoryLayout_->setSpacing(2);
    nav->addWidget(categoryBox_);

    auto* divider = new QFrame(content);
    divider->setObjectName("divider");
    divider->setFixedHeight(1);
    nav->addSpacing(10);
    nav->addWidget(divider);
    nav->addSpacing(10);

    // Pages that arrive later: visible, but disabled until their milestone.
    struct LaterPage {
        const char* icon;
        const char* text;
        const char* tooltip;
    };
    for (const LaterPage& page : {LaterPage{"zap", "Password Generator", "Coming in M11"},
                                  LaterPage{"shield", "Security", "Coming later (after M10)"},
                                  LaterPage{"settings", "Settings", "Coming in M12"}}) {
        auto* item = new NavItem(page.icon, page.text, 0, content);
        item->setCheckable(false);
        item->setEnabled(false);
        item->setToolTip(page.tooltip);
        nav->addWidget(item);
    }
    nav->addStretch();

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("navScroll");
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* status = new StatusCard(this);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 22, 16, 16);
    layout->setSpacing(4);
    layout->addWidget(logo);
    layout->addSpacing(4);
    layout->addWidget(wordmark);
    layout->addWidget(tagline);
    layout->addSpacing(20);
    layout->addWidget(scroll, 1);
    layout->addSpacing(12);
    layout->addWidget(status);

    // --- Wiring ---
    connect(allItems_, &QPushButton::clicked, this, &Sidebar::allItemsChosen);
    connect(favorites_, &QPushButton::clicked, this, &Sidebar::favoritesChosen);
    connect(header, &QPushButton::clicked, this, [this] { setCategoriesExpanded(!categoriesExpanded_); });
    connect(status, &StatusCard::lockRequested, this, &Sidebar::lockRequested);
    connect(status, &StatusCard::quitRequested, this, &Sidebar::quitRequested);

    setCategoriesExpanded(true);
    allItems_->setChecked(true);
}

void Sidebar::setData(const std::vector<core::Category>& categories, const core::VaultCounts& counts) {
    removeCategoryItems();
    for (const core::Category& category : categories) {
        auto* item = new NavItem(categoryIcon(category.icon), QString::fromStdString(category.name),
                                 kCategoryIndent, categoryBox_);
        item->setCount(counts.in_category(category.id));
        const qlonglong id = category.id;
        connect(item, &QPushButton::clicked, this, [this, id] { emit categoryChosen(id); });
        filters_->addButton(item);
        categoryLayout_->addWidget(item);
        categoryItems_.push_back(item);
    }
    allItems_->setCount(counts.all);
    favorites_->setCount(counts.favorites);
    allItems_->setChecked(true);  // setChecked() doesn't emit clicked(), so no filter signal
}

void Sidebar::selectAllItems() {
    if (!allItems_->isChecked()) {
        allItems_->setChecked(true);
        emit allItemsChosen();
    }
}

void Sidebar::clear() {
    removeCategoryItems();
    // Counts are vault data too: replace them with nothing.
    allItems_->clearCount();
    favorites_->clearCount();
    allItems_->setChecked(true);
}

void Sidebar::setCategoriesExpanded(bool expanded) {
    categoriesExpanded_ = expanded;
    categoryBox_->setVisible(expanded);
    chevron_->setPixmap(iconPixmap(expanded ? "chevron-down" : "chevron-right",
                                   QColor(palette::kTextMuted), 16));
}

void Sidebar::removeCategoryItems() {
    for (NavItem* item : categoryItems_) {
        filters_->removeButton(item);
        item->deleteLater();  // deleted safely once Qt is back in its event loop
    }
    categoryItems_.clear();
    // If a category was selected, fall back to All Items.
    if (filters_->checkedButton() == nullptr) {
        allItems_->setChecked(true);
    }
}

}  // namespace vault::ui
