#include "ui/screens/settings_page.h"
#include "ui/text.h"
#include "ui/language.h"

#include <QAbstractItemView>
#include <QButtonGroup>
#include <QComboBox>
#include <QDateTime>
#include <QLocale>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QtGlobal>
#include <algorithm>
#include <initializer_list>
#include <utility>
#include <vector>

#include "core/init.h"
#include "core/vault_stats.h"  // time_ago
#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/tray.h"
#include "ui/widgets/overlay_scroll_bar.h"
#include "ui/widgets/toggle_switch.h"

#ifndef VAULT_VERSION
#define VAULT_VERSION "development"
#endif

namespace vault::ui {

namespace {

// A Data & Maintenance row: a button whose contents (icon, title, wrapping hint) are laid out
// inside it. An ordinary QPushButton sizes itself from its own text, which it has none of, so a
// hint wrapping onto a second line would be cut off. This one asks its layout instead: it is as
// tall as its contents need at the width it gets ("height for width").
class DataRowButton : public QPushButton {
public:
    using QPushButton::QPushButton;

    [[nodiscard]] bool hasHeightForWidth() const override { return layout() != nullptr; }
    [[nodiscard]] int heightForWidth(int width) const override {
        return layout() == nullptr ? QPushButton::heightForWidth(width)
                                   : std::max(minimumHeight(), layout()->totalHeightForWidth(width));
    }
    [[nodiscard]] QSize sizeHint() const override {
        return layout() == nullptr ? QPushButton::sizeHint() : layout()->totalSizeHint().expandedTo(minimumSize());
    }
    [[nodiscard]] QSize minimumSizeHint() const override {
        return layout() == nullptr ? QPushButton::minimumSizeHint() : layout()->totalMinimumSize();
    }
};

constexpr int kRightColumnWidth = 320;  // the vault's dashboard column

struct SectionInfo {
    const char* icon;
    const char* title;
    const char* subtitle;  // in the list
    const char* heading;   // over the section's content
    const char* about;     // under that heading
};

// In the order of the reference image. (Marked for translation here, translated where shown.)
const SectionInfo kSections[] = {
    {"settings", QT_TRANSLATE_NOOP("Text", "General"), QT_TRANSLATE_NOOP("Text", "App behavior and defaults"), QT_TRANSLATE_NOOP("Text", "General Settings"), QT_TRANSLATE_NOOP("Text", "Configure the core behavior of VAULT.")},
    {"shield", QT_TRANSLATE_NOOP("Text", "Security & Privacy"), QT_TRANSLATE_NOOP("Text", "Clipboard, reveal and history"), QT_TRANSLATE_NOOP("Text", "Security & Privacy"),
     QT_TRANSLATE_NOOP("Text", "How VAULT protects what you copy and reveal.")},
    {"lock", QT_TRANSLATE_NOOP("Text", "Auto-Lock"), QT_TRANSLATE_NOOP("Text", "Automatic locking and idle rules"), QT_TRANSLATE_NOOP("Text", "Auto-Lock"),
     QT_TRANSLATE_NOOP("Text", "Lock VAULT by itself when you step away.")},
    {"zap", QT_TRANSLATE_NOOP("Text", "Password Generator"), QT_TRANSLATE_NOOP("Text", "What new passwords start as"), QT_TRANSLATE_NOOP("Text", "Password Generator"),
     QT_TRANSLATE_NOOP("Text", "The preset and length the generator and the editor's dice start with.")},
    {"cloud", QT_TRANSLATE_NOOP("Text", "Backup & Sync"), QT_TRANSLATE_NOOP("Text", "Backups, export and data"), QT_TRANSLATE_NOOP("Text", "Backup & Sync"), QT_TRANSLATE_NOOP("Text", "Keep a copy of your vault safe.")},
    {"palette", QT_TRANSLATE_NOOP("Text", "Appearance"), QT_TRANSLATE_NOOP("Text", "Theme, colors and motion"), QT_TRANSLATE_NOOP("Text", "Appearance"), QT_TRANSLATE_NOOP("Text", "Personalize the look and feel of VAULT.")},
    {"sliders-horizontal", QT_TRANSLATE_NOOP("Text", "Advanced"), QT_TRANSLATE_NOOP("Text", "Shortcuts and reset"), QT_TRANSLATE_NOOP("Text", "Advanced"), QT_TRANSLATE_NOOP("Text", "Keyboard shortcuts, and starting over.")},
    {"info", QT_TRANSLATE_NOOP("Text", "About"), QT_TRANSLATE_NOOP("Text", "Versions and licences"), QT_TRANSLATE_NOOP("Text", "About VAULT"), QT_TRANSLATE_NOOP("Text", "What VAULT is built with.")},
};

void setSelectedLook(QWidget* widget, bool selected) {
    widget->setProperty("selected", selected);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

QLabel* label(const QString& text, const char* name, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setObjectName(name);
    return l;
}

QFrame* rowDivider(QWidget* parent) {
    auto* line = new QFrame(parent);
    line->setObjectName("divider");
    line->setFixedHeight(1);
    return line;
}

// A card's heading: a sky-blue icon, its title and a line under it.
QHBoxLayout* heading(const QString& iconName, const QString& title, const QString& about, QWidget* card,
                     QLabel** iconOut = nullptr, QLabel** titleOut = nullptr, QLabel** aboutOut = nullptr) {
    auto* icon = new QLabel(card);
    icon->setPixmap(iconPixmap(iconName, QColor(palette::kColorSky), 26));
    icon->setFixedWidth(34);
    icon->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    auto* text = label(title, "cardTitle", card);
    auto* sub = label(about, "generatorCaption", card);
    sub->setWordWrap(true);
    auto* words = new QVBoxLayout;
    words->setSpacing(2);
    words->addWidget(text);
    words->addWidget(sub);
    auto* row = new QHBoxLayout;
    row->setSpacing(10);
    row->addWidget(icon, 0, Qt::AlignTop);
    row->addLayout(words, 1);
    if (iconOut != nullptr) {
        *iconOut = icon;
    }
    if (titleOut != nullptr) {
        *titleOut = text;
    }
    if (aboutOut != nullptr) {
        *aboutOut = sub;
    }
    return row;
}

// A rounded box holding rows separated by thin lines (the reference's "Application" box).
class Group : public QFrame {
public:
    explicit Group(QWidget* parent) : QFrame(parent) {
        setObjectName("settingsGroup");
        layout_ = new QVBoxLayout(this);
        layout_->setContentsMargins(0, 4, 0, 4);
        layout_->setSpacing(0);
    }
    void add(QWidget* row) {
        if (layout_->count() > 0) {
            auto* line = rowDivider(this);
            auto* inset = new QHBoxLayout;
            inset->setContentsMargins(14, 0, 14, 0);
            inset->addWidget(line);
            layout_->addLayout(inset);
        }
        layout_->addWidget(row);
    }

private:
    QVBoxLayout* layout_;
};

// One row: an icon, a title with a hint under it, and the control on the right.
// One row: an icon, a title with a hint under it, and the control on the right. When the row is
// too narrow for the words and the control side by side, the control moves under the words
// (lined up with them), so the text is never squeezed into a thin column.
class SettingRow : public QWidget {
public:
    SettingRow(const QString& iconName, const QString& title, const QString& hint, QWidget* control, QWidget* parent)
        : QWidget(parent), control_(control) {
        setObjectName("settingsRow");
        // S2: found by the Ctrl+K palette (SettingsPage::searchTargets).
        setProperty("searchTitle", title);
        setProperty("searchHint", hint.trimmed());
        setProperty("searchIcon", iconName);
        auto* icon = new QLabel(this);
        icon->setPixmap(iconPixmap(iconName, QColor(palette::kTextSecondary), 22));
        icon->setFixedWidth(kIcon);
        icon->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        auto* titleLabel = label(title, "settingsRowTitle", this);
        titleLabel->setWordWrap(true);
        auto* hintLabel = label(hint, "settingsRowHint", this);
        hintLabel->setWordWrap(true);
        hintLabel->setVisible(!hint.isEmpty());  // no empty line pushing the title up
        words_ = new QWidget(this);
        auto* words = new QVBoxLayout(words_);
        words->setContentsMargins(0, 0, 0, 0);
        words->setSpacing(2);
        titleLabel->setParent(words_);
        hintLabel->setParent(words_);
        words->addWidget(titleLabel);
        words->addWidget(hintLabel);
        control_->setParent(this);
        grid_ = new QGridLayout(this);
        grid_->setContentsMargins(kSide, 10, kSide, 10);
        grid_->setHorizontalSpacing(kGap);
        grid_->setVerticalSpacing(8);
        grid_->addWidget(icon, 0, 0, Qt::AlignTop | Qt::AlignLeft);
        grid_->setColumnStretch(1, 1);
        // Never wider than the narrow form needs, so a short card never pushes it out of view.
        setMinimumWidth(2 * kSide + kIcon + kGap + std::max(kWordsMin, control_->minimumSizeHint().width()));
        arrange(false);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        const int wide = 2 * kSide + kIcon + kGap + kWordsMin + kGap + control_->sizeHint().width();
        arrange(width() < wide);
    }

private:
    static constexpr int kIcon = 30;
    static constexpr int kSide = 14;
    static constexpr int kGap = 12;
    static constexpr int kWordsMin = 220;  // below this the words would wrap into a thin column

    void arrange(bool stacked) {
        if (arranged_ && stacked == stacked_) {
            return;
        }
        arranged_ = true;
        stacked_ = stacked;
        grid_->removeWidget(words_);
        grid_->removeWidget(control_);
        if (stacked) {
            grid_->addWidget(words_, 0, 1);
            grid_->addWidget(control_, 1, 1, Qt::AlignLeft);  // under the words, lined up with them
            grid_->setColumnStretch(2, 0);
        } else {
            grid_->addWidget(words_, 0, 1, Qt::AlignVCenter);
            grid_->addWidget(control_, 0, 2, Qt::AlignVCenter | Qt::AlignRight);
        }
    }

    QWidget* control_;
    QWidget* words_ = nullptr;
    QGridLayout* grid_ = nullptr;
    bool stacked_ = false;
    bool arranged_ = false;
};

QWidget* settingRow(const QString& iconName, const QString& title, const QString& hint, QWidget* control,
                    QWidget* parent) {
    return new SettingRow(iconName, title, hint, control, parent);
}

// A settings dropdown as wide as its longest choice (between `minWidth` and kMaxComboWidth). A
// choice too long for that (e.g. a 32-character category) ends in "…" in the closed box, with the
// full name as a tooltip; the open list is always wide enough to show every choice in full.
class FittedCombo : public QComboBox {
public:
    FittedCombo(QWidget* parent, int minWidth) : QComboBox(parent), minWidth_(minWidth) {}

    QSize sizeHint() const override { return {std::clamp(fullWidth(), minWidth_, kMaxComboWidth), 40}; }
    QSize minimumSizeHint() const override { return {minWidth_, 40}; }

    void showPopup() override {
        view()->setMinimumWidth(std::max(width(), fullWidth()));
        QComboBox::showPopup();
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        const QRect field = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this);
        const int room = field.width() - (option.currentIcon.isNull() ? 0 : option.iconSize.width() + 6);
        const QString full = option.currentText;
        option.currentText = fontMetrics().elidedText(full, Qt::ElideRight, room);
        // The full name as a tooltip while it's cut short; a tooltip set elsewhere is left alone.
        const QString tip = option.currentText == full ? QString() : full;
        if (toolTip() == shownTip_ && tip != shownTip_) {
            setToolTip(tip);
            shownTip_ = tip;
        }
        painter.drawControl(QStyle::CE_ComboBoxLabel, option);
    }

private:
    static constexpr int kMaxComboWidth = 260;

    // The width that shows the longest choice in full: text, icon, the 12 px padding on each side,
    // the 30 px arrow area, and a little air.
    int fullWidth() const {
        int longest = 0;
        for (int i = 0; i < count(); ++i) {
            int width = fontMetrics().horizontalAdvance(itemText(i));
            if (!itemIcon(i).isNull()) {
                width += iconSize().width() + 6;
            }
            longest = std::max(longest, width);
        }
        return longest + 2 * 12 + 30 + 8;
    }

    int minWidth_;
    QString shownTip_;  // the name tooltip this box set itself
};

QComboBox* combo(QWidget* parent, int minWidth = 170) {
    auto* box = new FittedCombo(parent, minWidth);
    box->setObjectName("editorCombo");
    box->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    box->setFixedHeight(40);
    box->setCursor(Qt::PointingHandCursor);
    box->view()->setCursor(Qt::PointingHandCursor);
    return box;
}

QLabel* groupTitle(const QString& text, QWidget* parent) {
    return label(text, "settingsGroupTitle", parent);
}

QLabel* note(const QString& text, QWidget* parent) {
    auto* l = label(text, "generatorCaption", parent);
    l->setWordWrap(true);
    return l;
}

// A section's content scrolls inside the card when the window is short.
QWidget* scrolling(QWidget* body, QWidget* parent) {
    auto* scroll = new QScrollArea(parent);
    scroll->setObjectName("detailScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(body);
    roundScrollCorners(scroll, QMargins(0, 0, 0, 0), 10);
    new OverlayScrollBar(scroll, parent);
    return scroll;
}

QString minutesText(int minutes) {
    if (minutes == 0) {
        return Text::tr("Never");
    }
    return minutesCount(minutes);
}

}  // namespace

SettingsPage::SettingsPage(QWidget* parent) : QWidget(parent) {
    sectionsCard_ = buildSectionsCard();
    contentCard_ = buildContentCard();
    rightColumn_ = buildRightColumn();

    auto* columns = new QHBoxLayout(this);
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(16);
    columns->addWidget(sectionsCard_, 5);
    columns->addWidget(contentCard_, 6);
    columns->addWidget(rightColumn_);

    setSettings(settings_);
    showSection(0, false);
}

QFrame* SettingsPage::buildSectionsCard() {
    auto* card = new QFrame(this);
    card->setObjectName("generatorCard");
    makeGlass(card);
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(12, 12, 6, 12);
    auto* list = new QWidget;
    auto* layout = new QVBoxLayout(list);
    layout->setContentsMargins(0, 0, 6, 0);
    layout->setSpacing(4);
    cardLayout->addWidget(scrolling(list, card));  // a short window: the sections scroll

    sections_ = new QButtonGroup(this);
    sections_->setExclusive(true);
    int index = 0;
    for (const SectionInfo& info : kSections) {
        auto* button = new QPushButton(list);
        button->setObjectName("settingsSection");
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::TabFocus);
        button->setMinimumHeight(64);
        auto* icon = new QLabel(button);
        icon->setObjectName("settingsSectionIcon");
        icon->setPixmap(iconPixmap(info.icon, QColor(palette::kTextPrimary), 22));
        icon->setFixedWidth(30);
        auto* title = label(Text::tr(info.title), "settingsSectionTitle", button);
        auto* sub = label(Text::tr(info.subtitle), "settingsSectionHint", button);
        for (QLabel* part : {icon, title, sub}) {
            part->setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        auto* words = new QVBoxLayout;
        words->setSpacing(1);
        words->addWidget(title);
        words->addWidget(sub);
        auto* row = new QHBoxLayout(button);
        row->setContentsMargins(14, 8, 12, 8);
        row->setSpacing(12);
        row->addWidget(icon);
        row->addLayout(words, 1);
        sections_->addButton(button, index);
        connect(button, &QPushButton::toggled, this, [title, sub, icon, name = QString(info.icon)](bool on) {
            setSelectedLook(title, on);
            setSelectedLook(sub, on);
            icon->setPixmap(iconPixmap(name, QColor(on ? palette::kTextOnAccent : palette::kTextPrimary), 22));
        });
        layout->addWidget(button);
        ++index;
    }
    layout->addStretch(1);
    connect(sections_, &QButtonGroup::idClicked, this, [this](int id) { showSection(id, true); });
    return card;
}

QFrame* SettingsPage::buildContentCard() {
    auto* card = new QFrame(this);
    card->setObjectName("generatorCard");
    makeGlass(card);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(20, 20, 14, 16);
    layout->setSpacing(16);
    layout->addLayout(heading("settings", "", "", card, &contentIcon_, &contentTitle_, &contentSubtitle_));

    pages_ = new QStackedWidget(card);
    pages_->addWidget(scrolling(buildGeneral(), card));
    pages_->addWidget(scrolling(buildSecurity(), card));
    pages_->addWidget(scrolling(buildAutoLock(), card));
    pages_->addWidget(scrolling(buildGenerator(), card));
    pages_->addWidget(scrolling(buildBackup(), card));
    pages_->addWidget(scrolling(buildAppearance(), card));
    pages_->addWidget(scrolling(buildAdvanced(), card));
    pages_->addWidget(scrolling(buildAbout(), card));
    layout->addWidget(pages_, 1);
    return card;
}

QWidget* SettingsPage::buildGeneral() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);

    layout->addWidget(groupTitle(Text::tr("Default Actions"), body));
    defaultCategory_ = combo(body);
    auto* actions = new Group(body);
    actions->add(settingRow("tag", Text::tr("Default category for new credentials"),
                            Text::tr("Used when you add a credential while no category is chosen in the sidebar."),
                            defaultCategory_, actions));
    layout->addWidget(actions);
    connect(defaultCategory_, &QComboBox::currentIndexChanged, this, [this] { changed(); });

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Help"), body));
    showTooltips_ = new ToggleSwitch;
    auto* help = new Group(body);
    help->add(settingRow("info", Text::tr("Show tooltips"),
                         Text::tr("Short explanations when you point at buttons, checks and rows. Turn off if they get in "
                         "the way."),
                         showTooltips_, help));
    layout->addWidget(help);
    connect(showTooltips_, &ToggleSwitch::toggled, this, [this] { changed(); });

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Application"), body));
    // M17: Windows start-up and the tray (the choices live in preferences.txt, outside the vault,
    // because they count before unlocking; the start-up entry is read from Windows itself).
    auto* application = new Group(body);
    startWithWindows_ = new ToggleSwitch;
    startMinimized_ = new ToggleSwitch;
    notifications_ = new ToggleSwitch;
    closeToTray_ = new ToggleSwitch;
    application->add(settingRow("app-window", Text::tr("Start VAULT with Windows"),
                                Text::tr("Opens when you sign in to Windows, always locked."), startWithWindows_, application));
    QWidget* minimizedRow = settingRow("laptop", Text::tr("Start minimized to system tray"),
                                       Text::tr("When Windows starts VAULT, it waits as an icon by the clock instead of a window."),
                                       startMinimized_, application);
    application->add(minimizedRow);
    application->add(settingRow("bell", Text::tr("Show notifications"),
                                Text::tr("Small pop-ups: VAULT locked while hidden, still running in the tray, or a backup is "
                                "due. Never a password, name or website."),
                                notifications_, application));
    QWidget* closeRow = settingRow("power", Text::tr("Minimize to tray on close"),
                                   Text::tr("The close button hides VAULT by the clock instead of quitting. Quit from the "
                                   "tray icon's menu."),
                                   closeToTray_, application);
    application->add(closeRow);
    layout->addWidget(application);
    if (!Tray::available()) {  // Windows offers no notification area: nothing to hide in
        for (QWidget* row : {minimizedRow, closeRow}) {
            row->setEnabled(false);
            row->setToolTip(Text::tr("Windows shows no notification area here"));
        }
    }
    connect(startWithWindows_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!fillingAppearance_) {
            emit startWithWindowsChanged(on);
        }
    });
    for (ToggleSwitch* toggle : {startMinimized_, notifications_, closeToTray_}) {
        connect(toggle, &ToggleSwitch::toggled, this, [this] {
            if (!fillingAppearance_) {
                core::Preferences next = appearance_;
                next.start_minimized = startMinimized_->isChecked();
                next.notifications = notifications_->isChecked();
                next.close_to_tray = closeToTray_->isChecked();
                chooseAppearance(next);
            }
        });
    }

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Language"), body));
    // L3: each language in its own name, so anyone can find theirs whatever VAULT shows now.
    language_ = combo(body, 180);
    addLanguageChoices(*language_);
    connect(language_, &QComboBox::currentIndexChanged, this, [this] {
        if (fillingAppearance_) {
            return;
        }
        core::Preferences next = appearance_;
        next.language = language_->currentData().toString().toStdString();
        chooseAppearance(next);
    });
    auto* languageGroup = new Group(body);
    languageGroup->add(settingRow("globe", Text::tr("Application language"),
                                  Text::tr("Applies when VAULT starts again. Follow Windows uses Windows' display "
                                           "language when VAULT has it, otherwise English."),
                                  language_, languageGroup));
    layout->addWidget(languageGroup);
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildSecurity() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);

    layout->addWidget(groupTitle(Text::tr("Clipboard"), body));
    clipboard_ = combo(body, 140);
    for (const int seconds : core::kClipboardChoices) {
        clipboard_->addItem(QString(Text::tr("%1 seconds")).arg(seconds), seconds);
    }
    auto* clipboard = new Group(body);
    clipboard->add(settingRow("clipboard", Text::tr("Clear copied passwords after"),
                              Text::tr("VAULT wipes a copied password from the clipboard, unless something else was copied since."),
                              clipboard_, clipboard));
    layout->addWidget(clipboard);
    connect(clipboard_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    layout->addWidget(note(Text::tr("The new time applies from your next copy."), body));

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Privacy"), body));
    revealHide_ = combo(body, 140);
    for (const int seconds : core::kRevealHideChoices) {
        revealHide_->addItem(seconds == 0 ? QString(Text::tr("Never")) : QString(Text::tr("%1 seconds")).arg(seconds), seconds);
    }
    rememberSearches_ = new ToggleSwitch;
    keepOldPasswords_ = new ToggleSwitch;
    recentGenerations_ = new ToggleSwitch;
    websiteIcons_ = new ToggleSwitch;
    recentMinutes_ = combo(body, 140);
    for (const int minutes : core::kRecentMinutesChoices) {
        recentMinutes_->addItem(minutesCount(minutes), minutes);
    }
    auto* privacy = new Group(body);
    privacy->add(settingRow("eye", Text::tr("Hide shown passwords after"),
                            Text::tr("A password you reveal in the details goes back to dots by itself."), revealHide_, privacy));
    privacy->add(settingRow("rotate-ccw-key", Text::tr("Keep previous passwords"),
                            Text::tr("When you change a password, the last 5 are kept, encrypted, in its Activity tab. "
                            "Off: the kept ones are deleted."),
                            keepOldPasswords_, privacy));
    privacy->add(settingRow("search", Text::tr("Remember recent searches"),
                            Text::tr("Shown under an empty search box; kept in memory only and cleared on lock."),
                            rememberSearches_, privacy));
    privacy->add(settingRow("zap", Text::tr("Keep Recent Generations"),
                            Text::tr("The generator page keeps your last copied or saved passwords, hidden as dots."),
                            recentGenerations_, privacy));
    privacy->add(settingRow("clock", Text::tr("Keep each one for"), Text::tr("Then it is wiped from memory."), recentMinutes_, privacy));
    privacy->add(settingRow("globe", Text::tr("Show website icons"),
                            Text::tr("VAULT asks each site for its own icon (the site learns it was asked from this "
                            "PC), and checks for a new logo once a day. Off: letters, and VAULT stays offline."),
                            websiteIcons_, privacy));
    layout->addWidget(privacy);
    connect(revealHide_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    connect(rememberSearches_, &ToggleSwitch::toggled, this, [this] { changed(); });
    connect(keepOldPasswords_, &ToggleSwitch::toggled, this, [this] { changed(); });
    connect(recentGenerations_, &ToggleSwitch::toggled, this, [this] { changed(); });
    connect(websiteIcons_, &ToggleSwitch::toggled, this, [this] { changed(); });
    connect(recentMinutes_, &QComboBox::currentIndexChanged, this, [this] { changed(); });

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Protection"), body));
    auto* protection = new Group(body);
    for (const auto& [iconName, title, hint] :
         {std::tuple{"eye-off", Text::tr("Shown passwords hide by themselves"),
                     Text::tr("Switching to another app or minimizing VAULT hides a revealed password.")},
          std::tuple{"shield-check", Text::tr("Locking clears everything on screen"),
                     Text::tr("The list, the details, the editor, searches and the clipboard are cleared, not just covered.")},
          std::tuple{"key-round", Text::tr("Encryption"), Text::tr("Everything you save is encrypted on this PC with XChaCha20-Poly1305, "
                                                "under a key protected by your master password (Argon2id).")}}) {
        auto* filler = new QWidget;
        filler->setFixedSize(1, 1);
        protection->add(settingRow(iconName, title, hint, filler, protection));
    }
    auto* changeMaster = new QPushButton(Text::tr("Change…"), protection);
    changeMaster->setCursor(Qt::PointingHandCursor);
    connect(changeMaster, &QPushButton::clicked, this, &SettingsPage::changeMasterPasswordRequested);
    protection->add(settingRow("lock", Text::tr("Master password"),
                               Text::tr("Change the password that unlocks VAULT. Your credentials stay as they are."),
                               changeMaster, protection));

    // The recovery key (R6): its words and buttons follow setRecoveryKey().
    auto* recoveryButtons = new QWidget;
    auto* recoveryLayout = new QHBoxLayout(recoveryButtons);
    recoveryLayout->setContentsMargins(0, 0, 0, 0);
    recoveryLayout->setSpacing(8);
    removeRecovery_ = new QPushButton(Text::tr("Remove"), recoveryButtons);
    removeRecovery_->setCursor(Qt::PointingHandCursor);
    setUpRecovery_ = new QPushButton(recoveryButtons);
    setUpRecovery_->setCursor(Qt::PointingHandCursor);
    recoveryLayout->addWidget(removeRecovery_);
    recoveryLayout->addWidget(setUpRecovery_);
    connect(setUpRecovery_, &QPushButton::clicked, this, &SettingsPage::recoveryKeyRequested);
    connect(removeRecovery_, &QPushButton::clicked, this, &SettingsPage::removeRecoveryKeyRequested);
    QWidget* recoveryRow = settingRow("life-buoy", Text::tr("Recovery key"), " ", recoveryButtons, protection);
    recoveryHint_ = recoveryRow->findChild<QLabel*>("settingsRowHint");
    protection->add(recoveryRow);
    setRecoveryKey(false);
    layout->addWidget(protection);
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildAutoLock() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);

    layout->addWidget(groupTitle(Text::tr("When you step away"), body));
    autoLock_ = combo(body, 150);
    for (const int minutes : core::kAutoLockChoices) {
        autoLock_->addItem(minutesText(minutes), minutes);
    }
    warning_ = combo(body, 150);
    for (const int seconds : core::kLockWarningChoices) {
        warning_->addItem(seconds == 0 ? QString(Text::tr("No warning")) : QString(Text::tr("%1 seconds before")).arg(seconds), seconds);
    }
    withWindows_ = new ToggleSwitch;
    lockOnMinimize_ = new ToggleSwitch;
    auto* idle = new Group(body);
    idle->add(settingRow("hourglass", Text::tr("Lock after"), Text::tr("Time without using VAULT (mouse or keyboard) before it locks."),
                         autoLock_, idle));
    countFrom_ = combo(body, 150);
    countFrom_->addItem(Text::tr("Last use"), false);
    countFrom_->addItem(Text::tr("Unlock"), true);
    idle->add(settingRow("clock", Text::tr("Count from"),
                         Text::tr("Last use: the time starts over whenever you use VAULT, so it locks once you step away. "
                         "Unlock: it locks that long after you unlock, even while you are using it."),
                         countFrom_, idle));
    idle->add(settingRow("bell", Text::tr("Warn before locking"),
                         Text::tr("A message counts down the last seconds, with a Stay unlocked button."),
                         warning_, idle));
    idle->add(settingRow("monitor", Text::tr("Lock with Windows"),
                         Text::tr("Lock when you lock Windows (Win+L), switch user or the PC goes to sleep."), withWindows_, idle));
    idle->add(settingRow("laptop", Text::tr("Lock when minimized"),
                         Text::tr("Lock as soon as VAULT is minimized to the taskbar. Handy on a shared PC."), lockOnMinimize_,
                         idle));
    layout->addWidget(idle);
    layout->addWidget(note(Text::tr("The card at the bottom of the sidebar shows the time left. Locking clears the screen, "
                           "the clipboard and anything you revealed."),
                           body));
    connect(autoLock_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    connect(warning_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    connect(countFrom_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    connect(withWindows_, &ToggleSwitch::toggled, this, [this] { changed(); });
    connect(lockOnMinimize_, &ToggleSwitch::toggled, this, [this] { changed(); });
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildGenerator() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);
    layout->addWidget(groupTitle(Text::tr("Starting point"), body));
    generatorPreset_ = combo(body);
    passwordLength_ = combo(body, 140);
    for (const int length : {12, 14, 16, 18, 20, 24, 28, 32, 40, 48, 56, 64}) {
        passwordLength_->addItem(QString(Text::tr("%1 characters")).arg(length), length);
    }
    passphraseWords_ = combo(body, 140);
    for (int words = core::kMinDefaultWords; words <= core::kMaxDefaultWords; ++words) {
        passphraseWords_->addItem(QString(Text::tr("%1 words")).arg(words), words);
    }
    auto* group = new Group(body);
    group->add(settingRow("zap", Text::tr("Start with"),
                          Text::tr("The preset chosen when you unlock: on the generator page and in the editor's dice."),
                          generatorPreset_, group));
    group->add(settingRow("shield-check", Text::tr("Strong length"), Text::tr("How many characters a Strong password has."),
                          passwordLength_, group));
    group->add(settingRow("brain", Text::tr("Memorable words"), Text::tr("How many words a Memorable passphrase has."), passphraseWords_,
                          group));
    layout->addWidget(group);
    layout->addWidget(note(Text::tr("Your own presets from the generator page can be chosen too. You can still change "
                           "everything on the page itself; this is only where it starts."),
                           body));
    connect(generatorPreset_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    connect(passwordLength_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    connect(passphraseWords_, &QComboBox::currentIndexChanged, this, [this] { changed(); });
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildAdvanced() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);

    layout->addWidget(groupTitle(Text::tr("Keyboard shortcuts"), body));
    struct Shortcut {
        QString keys;
        QString what;
    };
    const std::pair<QString, std::vector<Shortcut>> groups[] = {
        {Text::tr("Anywhere"), {{Text::tr("Ctrl+K"), Text::tr("Search or jump to anything")}, {Text::tr("Ctrl+L"), Text::tr("Lock VAULT")}}},
        {Text::tr("Credentials"),
         {{Text::tr("Ctrl+F"), Text::tr("Search credentials")},
          {Text::tr("Ctrl+N"), Text::tr("New credential")},
          {Text::tr("Ctrl+E"), Text::tr("Edit the chosen credential")},
          {Text::tr("Delete"), Text::tr("Delete the chosen credential")},
          {Text::tr("Ctrl+Z"), Text::tr("Undo a delete")},
          {Text::tr("Up / Down"), Text::tr("Move through the list")},
          {Text::tr("Alt+Up / Down"), Text::tr("Move a credential in My order")}}},
        {Text::tr("Editor"), {{Text::tr("Ctrl+S"), Text::tr("Save")}, {Text::tr("Esc"), Text::tr("Cancel")}}},
        {Text::tr("Categories (sidebar)"), {{"F2", Text::tr("Rename")}, {Text::tr("Delete"), Text::tr("Delete")}, {Text::tr("Alt+Up / Down"), Text::tr("Move up or down")}}},
        {Text::tr("Password Generator"), {{Text::tr("Ctrl+R"), Text::tr("Generate")}, {Text::tr("Ctrl+C"), Text::tr("Copy")}, {Text::tr("Ctrl+S"), Text::tr("Save to Vault")}}},
    };
    for (const auto& [title, keys] : groups) {
        layout->addWidget(label(title, "settingsRowHint", body));
        auto* group = new Group(body);
        for (const Shortcut& shortcut : keys) {
            auto* row = new QWidget(group);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(14, 8, 14, 8);
            rowLayout->addWidget(label(shortcut.what, "settingsRowTitle", row), 1);
            rowLayout->addWidget(label(shortcut.keys, "keycap", row));
            group->add(row);
        }
        layout->addWidget(group);
    }

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Start over"), body));
    auto* reset = new QPushButton(Text::tr("Reset all settings"), body);
    reset->setObjectName("secondaryButton");
    reset->setCursor(Qt::PointingHandCursor);
    reset->setFixedHeight(40);
    auto* resetGroup = new Group(body);
    resetGroup->add(settingRow("refresh-cw", Text::tr("Reset all settings"),
                               Text::tr("Every setting goes back to how VAULT came. Your credentials, categories and saved "
                               "presets are not touched."),
                               reset, resetGroup));
    layout->addWidget(resetGroup);

    // Asked once more before anything changes.
    resetConfirm_ = new QFrame(body);
    resetConfirm_->setObjectName("settingsConfirm");
    auto* confirmText = label(Text::tr("Reset every setting to its default?"), "settingsRowTitle", resetConfirm_);
    confirmText->setWordWrap(true);
    auto* cancel = new QPushButton(Text::tr("Cancel"), resetConfirm_);
    cancel->setObjectName("secondaryButton");
    auto* confirm = new QPushButton(Text::tr("Reset"), resetConfirm_);
    confirm->setObjectName("dangerButton");
    for (QPushButton* button : {cancel, confirm}) {
        button->setCursor(Qt::PointingHandCursor);
        button->setFixedHeight(36);
    }
    auto* confirmLayout = new QHBoxLayout(resetConfirm_);
    confirmLayout->setContentsMargins(14, 10, 14, 10);
    confirmLayout->setSpacing(8);
    confirmLayout->addWidget(confirmText, 1);
    confirmLayout->addWidget(cancel);
    confirmLayout->addWidget(confirm);
    resetConfirm_->hide();
    layout->addWidget(resetConfirm_);
    connect(reset, &QPushButton::clicked, this, [this] { resetConfirm_->show(); });
    connect(cancel, &QPushButton::clicked, this, [this] { resetConfirm_->hide(); });
    connect(confirm, &QPushButton::clicked, this, [this] {
        resetConfirm_->hide();
        setSettings(core::Settings{});
        emit settingsChanged(settings_);
    });
    layout->addStretch(1);
    return body;
}

// Backup & Sync: the same actions as the Data & Maintenance card (B1, B2), where people look for
// them first. Ctrl+K already lists them as actions, so these rows aren't search targets too.
QWidget* SettingsPage::buildBackup() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);
    struct Action {
        const char* icon;
        QString title;
        QString hint;
        QString button;
        void (SettingsPage::*signal)();
    };
    const auto addGroup = [&](const QString& title, std::initializer_list<Action> actions) {
        layout->addWidget(groupTitle(title, body));
        auto* group = new Group(body);
        for (const Action& action : actions) {
            auto* button = new QPushButton(action.button, group);
            button->setCursor(Qt::PointingHandCursor);
            connect(button, &QPushButton::clicked, this, action.signal);
            QWidget* row = settingRow(action.icon, action.title, action.hint, button, group);
            row->setProperty("searchTitle", QString());
            group->add(row);
        }
        layout->addWidget(group);
    };
    addGroup(Text::tr("Backups"),
             {{"hard-drive", Text::tr("Backup Vault"),
               Text::tr("Save an encrypted copy, e.g. on a USB stick. It opens with the master password (or recovery "
                        "key) the vault has now."),
               Text::tr("Back up…"), &SettingsPage::backupRequested},
              {"cloud-upload", Text::tr("Restore Backup"),
               Text::tr("Replace this vault with a backup. Your current vault is kept next to it as a safety copy."),
               Text::tr("Restore…"), &SettingsPage::restoreRequested},
              {"archive", Text::tr("Manage Backups"), Text::tr("Your backups, and undo a restore"), Text::tr("Open…"),
               &SettingsPage::manageBackupsRequested}});
    addGroup(Text::tr("Moving to or from another app"),
             {{"external-link", Text::tr("Export Vault"),
               Text::tr("A CSV file for another password manager. Its passwords are NOT encrypted."), Text::tr("Export…"),
               &SettingsPage::exportRequested},
              {"import", Text::tr("Import Data"), Text::tr("From Chrome, Bitwarden, 1Password and others"),
               Text::tr("Import…"), &SettingsPage::importRequested}});
    layout->addWidget(note(Text::tr("VAULT keeps your vault on this PC only and never sends it online, so there is no "
                                    "automatic sync. To use it on another PC, back it up here and restore the backup "
                                    "there."),
                           body));
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildAppearance() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);
    layout->addWidget(groupTitle(Text::tr("Theme"), body));
    auto* group = new Group(body);
    themeMode_ = combo(body);
    themeMode_->addItem(Text::tr("Dark"), static_cast<int>(core::ThemeChoice::Dark));
    themeMode_->addItem(Text::tr("Light"), static_cast<int>(core::ThemeChoice::Light));
    themeMode_->addItem(Text::tr("Follow Windows"), static_cast<int>(core::ThemeChoice::System));
    group->add(settingRow("palette", Text::tr("Theme mode"),
                          Text::tr("Dark is VAULT's own look. Follow Windows switches when Windows does (Settings > "
                          "Personalization > Colors)."),
                          themeMode_, group));
    layout->addWidget(group);

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Motion"), body));
    auto* motionGroup = new Group(body);
    animations_ = combo(body);
    animations_->addItem(Text::tr("Follow Windows"), static_cast<int>(core::MotionChoice::System));
    animations_->addItem(Text::tr("On"), static_cast<int>(core::MotionChoice::On));
    animations_->addItem(Text::tr("Off"), static_cast<int>(core::MotionChoice::Off));
    motionGroup->add(settingRow("zap", Text::tr("Animations"),
                                Text::tr("Off: nothing slides or fades; everything appears at once. Follow Windows uses its "
                                "\"Animation effects\" switch."),
                                animations_, motionGroup));
    layout->addWidget(motionGroup);
    connect(themeMode_, &QComboBox::currentIndexChanged, this, [this] {
        if (!fillingAppearance_) {
            core::Preferences next = appearance_;
            next.theme = static_cast<core::ThemeChoice>(themeMode_->currentData().toInt());
            chooseAppearance(next);
        }
    });
    connect(animations_, &QComboBox::currentIndexChanged, this, [this] {
        if (!fillingAppearance_) {
            core::Preferences next = appearance_;
            next.motion = static_cast<core::MotionChoice>(animations_->currentData().toInt());
            chooseAppearance(next);
        }
    });
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildAbout() {
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 6, 4);
    layout->setSpacing(10);

    layout->addWidget(groupTitle(Text::tr("Versions"), body));
    auto* versions = new Group(body);
    for (const auto& [iconName, name, version] :
         {std::tuple{"shield", QString("VAULT"), QString(VAULT_VERSION)},
          std::tuple{"layers", QString(Text::tr("Qt")), QString(qVersion())},
          std::tuple{"key-round", QString("libsodium"), QString::fromStdString(core::sodium_version())},
          std::tuple{"database", QString(Text::tr("SQLite")), QString::fromStdString(core::sqlite_version())}}) {
        versions->add(settingRow(iconName, name, QString(), label(version, "settingsValue", versions), versions));
    }
    layout->addWidget(versions);

    layout->addSpacing(8);
    layout->addWidget(groupTitle(Text::tr("Licences"), body));
    auto* licences = new Group(body);
    for (const auto& [name, licence] :
         {std::pair<QString, QString>{"Qt 6 (Widgets, Svg)", "LGPL v3"}, std::pair<QString, QString>{"libsodium", "ISC"},
          std::pair<QString, QString>{"SQLite", Text::tr("Public domain")}, std::pair<QString, QString>{"Inter 4.1", "SIL OFL 1.1"},
          std::pair<QString, QString>{"JetBrains Mono 2.304", "SIL OFL 1.1"},
          std::pair<QString, QString>{"Lucide icons 1.92.0", "ISC"}, std::pair<QString, QString>{Text::tr("EFF word lists"), "CC BY 3.0"},
          std::pair<QString, QString>{Text::tr("SecLists common passwords"), "MIT"}}) {
        auto* row = new QWidget(licences);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(14, 9, 14, 9);
        rowLayout->addWidget(label(name, "settingsRowTitle", row), 1);
        rowLayout->addWidget(label(licence, "settingsRowHint", row));
        licences->add(row);
    }
    layout->addWidget(licences);
    layout->addWidget(note(Text::tr("Each licence is bundled next to its files in resources/."), body));
    layout->addStretch(1);
    return body;
}

QWidget* SettingsPage::buildRightColumn() {
    auto* column = new QWidget(this);
    column->setFixedWidth(kRightColumnWidth);
    auto* layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);

    // Theme & Appearance: Light, Follow Windows (System) or Dark (M17).
    auto* theme = new QFrame(column);
    theme->setObjectName("generatorCard");
    makeGlass(theme);
    auto* themeLayout = new QVBoxLayout(theme);
    themeLayout->setContentsMargins(18, 18, 18, 18);
    themeLayout->setSpacing(12);
    themeLayout->addLayout(heading("palette", Text::tr("Theme & Appearance"), Text::tr("Personalize the look and feel of VAULT."), theme));
    themeLayout->addWidget(label(Text::tr("Theme Mode"), "settingsGroupTitle", theme));
    // One theme is always chosen: an exclusive group, so clicking the chosen tile again keeps its
    // highlight instead of switching it off.
    auto* tilesRow = new QWidget(theme);
    auto* tiles = new QHBoxLayout(tilesRow);
    tiles->setContentsMargins(0, 0, 0, 0);
    tiles->setSpacing(8);
    auto* themeChoice = new QButtonGroup(tilesRow);
    themeChoice->setExclusive(true);
    for (const auto& [iconName, name, choice] :
         {std::tuple{"sun", Text::tr("Light"), core::ThemeChoice::Light}, std::tuple{"monitor", Text::tr("System"), core::ThemeChoice::System},
          std::tuple{"moon", Text::tr("Dark"), core::ThemeChoice::Dark}}) {
        auto* tile = new QPushButton(tilesRow);
        tile->setObjectName("themeTile");
        tile->setCheckable(true);
        tile->setChecked(choice == appearance_.theme);
        themeChoice->addButton(tile);
        themeTiles_.push_back(tile);
        connect(tile, &QPushButton::clicked, this, [this, theme = choice] {
            if (!fillingAppearance_ && appearance_.theme != theme) {
                core::Preferences next = appearance_;
                next.theme = theme;
                chooseAppearance(next);
            }
        });
        // Choosing another tile: the highlight fades over to it (the picture is taken before it moves).
        connect(tile, &QPushButton::pressed, tilesRow, [tile, tilesRow] {
            if (!tile->isChecked()) {
                crossFade(tilesRow);
            }
        });
        tile->setCursor(Qt::PointingHandCursor);
        tile->setFixedHeight(66);
        tile->setToolTip(choice == core::ThemeChoice::System ? QString(Text::tr("Light or dark, as Windows is set"))
                         : choice == core::ThemeChoice::Light ? QString(Text::tr("Light colours"))
                                                              : QString(Text::tr("VAULT's own dark look")));
        auto* tileIcon = new QLabel(tile);
        tileIcon->setPixmap(iconPixmap(iconName, QColor(palette::kTextPrimary), 20));
        tileIcon->setAlignment(Qt::AlignCenter);
        auto* tileText = label(name, "themeTileText", tile);
        tileText->setAlignment(Qt::AlignCenter);
        auto* tileLayout = new QVBoxLayout(tile);
        tileLayout->setContentsMargins(4, 8, 4, 8);
        tileLayout->setSpacing(4);
        tileLayout->addWidget(tileIcon);
        tileLayout->addWidget(tileText);
        tiles->addWidget(tile);
    }
    themeLayout->addWidget(tilesRow);


    // Data & Maintenance: everything here needs the vault on disk first.
    auto* data = new QFrame(column);
    data->setObjectName("generatorCard");
    makeGlass(data);
    auto* dataLayout = new QVBoxLayout(data);
    dataLayout->setContentsMargins(18, 18, 18, 18);
    dataLayout->setSpacing(8);
    dataLayout->addLayout(heading("database", Text::tr("Data & Maintenance"), Text::tr("Manage your vault data and storage."), data));
    dataLayout->addSpacing(4);
    // B1: Backup, Restore and Manage Backups; B2: Export and Import.
    for (const auto& [iconName, title, hint, which] :
         {std::tuple{"hard-drive", Text::tr("Backup Vault"), Text::tr("Save an encrypted copy, e.g. on a USB stick"), 0},
          std::tuple{"cloud-upload", Text::tr("Restore Backup"), Text::tr("Replace this vault with a backup"), 1},
          std::tuple{"archive", Text::tr("Manage Backups"), Text::tr("Your backups, and undo a restore"), 4},
          std::tuple{"external-link", Text::tr("Export Vault"), Text::tr("A CSV file for another password manager"), 2},
          std::tuple{"import", Text::tr("Import Data"), Text::tr("From Chrome, Bitwarden, 1Password and others"), 3}}) {
        auto* row = new DataRowButton(data);
        row->setObjectName("dataRow");
        QSizePolicy grows(QSizePolicy::Preferred, QSizePolicy::Preferred);
        grows.setHeightForWidth(true);  // taller when the hint wraps
        row->setSizePolicy(grows);
        row->setMinimumHeight(54);
        {
            row->setCursor(Qt::PointingHandCursor);
            row->setToolTip(which == 2   ? QString(Text::tr("Writes every password, NOT encrypted, to a CSV file you can import "
                                                   "elsewhere. It asks for your master password first."))
                            : which == 3 ? QString(Text::tr("Reads a CSV file exported from another password manager or a "
                                                   "browser. You see what will be added before anything is saved."))
                            : which == 0 ? QString(Text::tr("The copy is your vault itself, still encrypted: it opens with the "
                                                   "master password (or recovery key) the vault has now."))
                            : which == 1 ? QString(Text::tr("Pick a backup file. Your current vault is kept next to it as a "
                                                   "safety copy."))
                                         : QString(Text::tr("See the backups you made, restore one, or switch back to the vault "
                                                   "from before your last restore.")));
        }
        const QColor tint(palette::kColorSky);
        auto* rowIcon = new QLabel(row);
        rowIcon->setPixmap(iconPixmap(iconName, tint, 20));
        auto* words = new QVBoxLayout;
        words->setSpacing(1);
        words->addWidget(label(title, "dataRowTitle", row));
        auto* hintLabel = label(hint, "dataRowHint", row);
        hintLabel->setWordWrap(true);  // a long hint wraps; the row grows to fit it
        words->addWidget(hintLabel);
        auto* chevron = new QLabel(row);
        chevron->setPixmap(iconPixmap("chevron-right", QColor(palette::kTextMuted), 16));
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(12, 6, 10, 6);
        rowLayout->setSpacing(10);
        rowLayout->addWidget(rowIcon);
        rowLayout->addLayout(words, 1);
        rowLayout->addWidget(chevron);
        dataLayout->addWidget(row);
        if (which == 0) {
            connect(row, &QPushButton::clicked, this, &SettingsPage::backupRequested);
        } else if (which == 1) {
            connect(row, &QPushButton::clicked, this, &SettingsPage::restoreRequested);
        } else if (which == 4) {
            connect(row, &QPushButton::clicked, this, &SettingsPage::manageBackupsRequested);
        } else if (which == 2) {
            connect(row, &QPushButton::clicked, this, &SettingsPage::exportRequested);
        } else if (which == 3) {
            connect(row, &QPushButton::clicked, this, &SettingsPage::importRequested);
        }
    }
    lastBackup_ = new QWidget(data);
    {
        lastBackupIcon_ = new QLabel(lastBackup_);
        lastBackupText_ = label(QString(), "settingsRowHint", lastBackup_);
        auto* row = new QHBoxLayout(lastBackup_);
        row->setContentsMargins(4, 4, 0, 0);
        row->setSpacing(6);
        lastBackupText_->setWordWrap(true);  // a long line wraps instead of being cut off
        lastBackupIcon_->setAlignment(Qt::AlignTop);
        row->addWidget(lastBackupIcon_, 0, Qt::AlignTop);
        row->addWidget(lastBackupText_, 1);
    }
    dataLayout->addWidget(lastBackup_);
    showLastBackup(false);
    dataLayout->addStretch(1);

    layout->addWidget(theme);
    layout->addWidget(data, 1);
    rightCards_ = {theme, data};
    return column;
}

// --- S2: the Ctrl+K palette finds every setting ---

namespace {

// Words people may type for a setting that aren't in its name or description (by its title).
QString extraWordsFor(const QString& title) {
    // (Made on first use, after the language is loaded: the titles are compared as shown.)
    static const std::pair<QString, QString> kWords[] = {
        {Text::tr("Theme"), Text::tr("dark light mode colour color night")},
        {Text::tr("Animations"), Text::tr("motion reduce movement effects")},
        {Text::tr("Clear copied passwords after"), Text::tr("clipboard timeout")},
        {Text::tr("Hide shown passwords after"), Text::tr("reveal timeout dots")},
        {Text::tr("Show website icons"), Text::tr("logos favicons internet offline")},
        {Text::tr("Keep previous passwords"), Text::tr("old password history")},
        {Text::tr("Master password"), Text::tr("change main password")},
        {Text::tr("Recovery key"), Text::tr("forgot forgotten lost reset code")},
        {Text::tr("Show tooltips"), Text::tr("help hints")},
        {Text::tr("Start VAULT with Windows"), Text::tr("startup boot login autostart")},
        {Text::tr("Start minimized to system tray"), Text::tr("startup hidden tray")},
        {Text::tr("Minimize to tray on close"), Text::tr("close x tray background")},
        {Text::tr("Show notifications"), Text::tr("popups alerts toasts")},
        {Text::tr("Remember recent searches"), Text::tr("history search")},
    };
    for (const auto& [name, words] : kWords) {
        if (title.startsWith(name, Qt::CaseInsensitive)) {
            return words;
        }
    }
    return {};
}

// A blue glow over a setting the palette went to: in quickly, then fading out.
class SettingGlow : public QWidget {
public:
    explicit SettingGlow(QWidget* row) : QWidget(row) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(row->rect());
        auto* glow = new QVariantAnimation(this);
        // In quickly, stays lit for kHold, then fades out slowly.
        constexpr int total = motion::kFast + motion::kHold + motion::kShowpiece;
        glow->setDuration(total);
        glow->setKeyValueAt(0.0, 0.0);
        glow->setKeyValueAt(static_cast<qreal>(motion::kFast) / total, 1.0);
        glow->setKeyValueAt(static_cast<qreal>(motion::kFast + motion::kHold) / total, 1.0);
        glow->setKeyValueAt(1.0, 0.0);
        connect(glow, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            strength_ = value.toReal();
            update();
        });
        connect(glow, &QVariantAnimation::finished, this, &QObject::deleteLater);
        show();
        raise();
        glow->start();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor fill(palette::kColorPrimary);
        fill.setAlphaF(0.22 * strength_);
        QColor edge(palette::kColorPrimary);
        edge.setAlphaF(0.8 * strength_);
        painter.setPen(QPen(edge, 1.5));
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 10, 10);
    }

private:
    qreal strength_ = 0;
};

}  // namespace

std::vector<SettingsPage::SearchTarget> SettingsPage::searchTargets() const {
    std::vector<SearchTarget> targets;
    for (int section = 0; section < pages_->count() && section < static_cast<int>(std::size(kSections)); ++section) {
        for (QWidget* row : pages_->widget(section)->findChildren<QWidget*>()) {
            const QString title = row->property("searchTitle").toString();
            if (title.isEmpty()) {
                continue;
            }
            SearchTarget target;
            target.section = section;
            target.sectionName = Text::tr(kSections[section].title);
            target.title = title;
            target.hint = row->property("searchHint").toString();
            target.icon = row->property("searchIcon").toString();
            target.words = extraWordsFor(title);
            target.row = row;
            targets.push_back(std::move(target));
        }
    }
    return targets;
}

std::vector<SettingsPage::SectionTarget> SettingsPage::sections() {
    std::vector<SectionTarget> list;
    for (int i = 0; i < static_cast<int>(std::size(kSections)); ++i) {
        list.push_back({i, Text::tr(kSections[i].title), Text::tr(kSections[i].subtitle), kSections[i].icon});
    }
    return list;
}

void SettingsPage::showSectionAt(int index) { showSection(index, true); }

void SettingsPage::showSetting(int section, QWidget* row) {
    showSection(section, false);
    QPointer<QWidget> target(row);
    // Once the section is laid out: scroll it into view, then glow over it.
    QTimer::singleShot(0, this, [target] {
        if (target.isNull()) {
            return;
        }
        for (QWidget* up = target->parentWidget(); up != nullptr; up = up->parentWidget()) {
            if (auto* scroll = qobject_cast<QScrollArea*>(up)) {
                scroll->ensureWidgetVisible(target, 0, 24);
                break;
            }
        }
        if (motion::enabled()) {
            new SettingGlow(target);
        }
    });
}

void SettingsPage::showSection(int index, bool animate) {
    if (index < 0 || index >= pages_->count()) {
        return;
    }
    const SectionInfo& info = kSections[index];
    if (QAbstractButton* button = sections_->button(index); button != nullptr && !button->isChecked()) {
        button->setChecked(true);
    }
    contentIcon_->setPixmap(iconPixmap(info.icon, QColor(palette::kColorSky), 26));
    contentTitle_->setText(Text::tr(info.heading));
    contentSubtitle_->setText(Text::tr(info.about));
    if (pages_->currentIndex() != index) {
        pages_->setCurrentIndex(index);
        if (animate) {
            crossFade(contentCard_);
        }
    }
}

void SettingsPage::showFirstSection() {
    showSection(0, false);
}

void SettingsPage::showSecuritySection() {
    showSection(static_cast<int>(Section::Security), true);
}

void SettingsPage::setRecoveryKey(bool hasKey) {
    if (setUpRecovery_ == nullptr) {
        return;
    }
    setUpRecovery_->setText(hasKey ? Text::tr("Replace…") : Text::tr("Set up…"));
    setUpRecovery_->setToolTip(hasKey ? QString(Text::tr("Make a new recovery key. The old code stops working at once."))
                                      : QString(Text::tr("Make a recovery key: a code, shown once, to write down or print.")));
    removeRecovery_->setVisible(hasKey);
    removeRecovery_->setToolTip(Text::tr("Remove the recovery key. Its code stops working; only the master password "
                                "opens the vault."));
    if (recoveryHint_ != nullptr) {
        recoveryHint_->setText(hasKey ? QString(Text::tr("Set up. It opens your vault if you forget the master password; "
                                                "keep it somewhere safe, away from this PC."))
                                      : QString(Text::tr("Not set up. If you forget the master password, nobody can open "
                                                "your vault, you included.")));
    }
}

void SettingsPage::setCategories(const std::vector<core::Category>& categories) {
    categories_ = categories;
    fillCategoryChoices();
}

void SettingsPage::fillCategoryChoices() {
    const bool wasFilling = filling_;
    filling_ = true;
    defaultCategory_->clear();
    defaultCategory_->addItem(icon("inbox", QColor(palette::kTextSecondary), 16), Text::tr("Uncategorized"), qlonglong(-1));
    int chosen = 0;
    for (const core::Category& category : categories_) {
        defaultCategory_->addItem(icon(QString::fromStdString(category.icon), QColor(palette::kTextSecondary), 16),
                                  QString::fromStdString(category.name), qlonglong(category.id));
        if (settings_.default_category && *settings_.default_category == category.id) {
            chosen = defaultCategory_->count() - 1;
        }
    }
    defaultCategory_->setCurrentIndex(chosen);
    filling_ = wasFilling;
}

void SettingsPage::setSettings(const core::Settings& settings) {
    const bool backupChanged = settings_.last_backup_at != core::sanitized(settings).last_backup_at;
    settings_ = core::sanitized(settings);
    showLastBackup(backupChanged && isVisible());
    filling_ = true;
    autoLock_->setCurrentIndex(std::max(0, autoLock_->findData(settings_.auto_lock_minutes)));
    warning_->setCurrentIndex(std::max(0, warning_->findData(settings_.lock_warning_seconds)));
    withWindows_->setCheckedNow(settings_.lock_with_windows);
    countFrom_->setCurrentIndex(settings_.lock_from_unlock ? 1 : 0);
    clipboard_->setCurrentIndex(std::max(0, clipboard_->findData(settings_.clipboard_seconds)));
    revealHide_->setCurrentIndex(std::max(0, revealHide_->findData(settings_.reveal_hide_seconds)));
    lockOnMinimize_->setCheckedNow(settings_.lock_on_minimize);
    rememberSearches_->setCheckedNow(settings_.remember_searches);
    keepOldPasswords_->setCheckedNow(settings_.keep_password_history);
    showTooltips_->setCheckedNow(settings_.show_tooltips);
    websiteIcons_->setCheckedNow(settings_.show_website_icons);
    recentGenerations_->setCheckedNow(settings_.recent_generations);
    recentMinutes_->setCurrentIndex(std::max(0, recentMinutes_->findData(settings_.recent_minutes)));
    {
        int at = passwordLength_->findData(settings_.password_length);
        if (at < 0) {  // a length between the listed ones (e.g. from disk later): add it
            passwordLength_->addItem(QString(Text::tr("%1 characters")).arg(settings_.password_length), settings_.password_length);
            at = passwordLength_->count() - 1;
        }
        passwordLength_->setCurrentIndex(at);
    }
    passphraseWords_->setCurrentIndex(std::max(0, passphraseWords_->findData(settings_.passphrase_words)));
    fillPresetChoices();
    fillCategoryChoices();
    syncEnabled();
    filling_ = false;
}

void SettingsPage::syncEnabled() {
    warning_->setEnabled(autoLock_->currentData().toInt() != 0);
    countFrom_->setEnabled(autoLock_->currentData().toInt() != 0);
    recentMinutes_->setEnabled(recentGenerations_->isChecked());
}

void SettingsPage::setPresetNames(const QStringList& names) {
    presetNames_ = names;
    fillPresetChoices();
}

void SettingsPage::fillPresetChoices() {
    const bool wasFilling = filling_;
    filling_ = true;
    generatorPreset_->clear();
    // The data is the preset's saved name (English, in the settings); the words are translated.
    for (const auto& [iconName, key, name] : {std::tuple{"shield-check", "Strong", Text::tr("Strong")},
                                              std::tuple{"brain", "Memorable", Text::tr("Memorable")},
                                              std::tuple{"grip", "PIN", Text::tr("PIN")}}) {
        generatorPreset_->addItem(icon(iconName, QColor(palette::kTextSecondary), 16), name, QString(key));
    }
    for (const QString& name : presetNames_) {
        generatorPreset_->addItem(icon("sliders-horizontal", QColor(palette::kColorSky), 16), name, name);
    }
    // A saved preset that was deleted: back to Strong (the generator does the same).
    generatorPreset_->setCurrentIndex(
        std::max(0, generatorPreset_->findData(QString::fromStdString(settings_.generator_preset))));
    filling_ = wasFilling;
}

void SettingsPage::changed() {
    if (filling_) {
        return;
    }
    core::Settings next = settings_;
    next.auto_lock_minutes = autoLock_->currentData().toInt();
    next.lock_warning_seconds = warning_->currentData().toInt();
    next.lock_with_windows = withWindows_->isChecked();
    next.lock_from_unlock = countFrom_->currentData().toBool();
    next.clipboard_seconds = clipboard_->currentData().toInt();
    next.reveal_hide_seconds = revealHide_->currentData().toInt();
    next.lock_on_minimize = lockOnMinimize_->isChecked();
    next.remember_searches = rememberSearches_->isChecked();
    next.keep_password_history = keepOldPasswords_->isChecked();
    next.show_tooltips = showTooltips_->isChecked();
    next.show_website_icons = websiteIcons_->isChecked();
    next.recent_generations = recentGenerations_->isChecked();
    next.recent_minutes = recentMinutes_->currentData().toInt();
    next.generator_preset = generatorPreset_->currentData().toString().toStdString();
    next.password_length = passwordLength_->currentData().toInt();
    next.passphrase_words = passphraseWords_->currentData().toInt();
    const qlonglong category = defaultCategory_->currentData().toLongLong();
    next.default_category = category > 0 ? std::optional<std::int64_t>(category) : std::nullopt;
    next = core::sanitized(next);
    const bool warningTrimmed = next.lock_warning_seconds != warning_->currentData().toInt();
    settings_ = next;
    if (warningTrimmed) {  // e.g. 30 s of warning can't fit in 1 minute: show what was kept
        filling_ = true;
        warning_->setCurrentIndex(std::max(0, warning_->findData(settings_.lock_warning_seconds)));
        filling_ = false;
    }
    syncEnabled();
    emit settingsChanged(settings_);
}

QList<QWidget*> SettingsPage::glassPanels() const {
    QList<QWidget*> panels{sectionsCard_, contentCard_};
    panels.append(rightCards_);
    return panels;
}

void SettingsPage::setRightColumnVisible(bool visible) {
    rightColumn_->setVisible(visible);
}

void SettingsPage::setAppearance(const core::Preferences& appearance) {
    appearance_ = appearance;
    fillingAppearance_ = true;
    const int theme = static_cast<int>(appearance.theme);
    const core::ThemeChoice tileOrder[] = {core::ThemeChoice::Light, core::ThemeChoice::System, core::ThemeChoice::Dark};
    for (std::size_t i = 0; i < themeTiles_.size() && i < 3; ++i) {
        themeTiles_[i]->setChecked(tileOrder[i] == appearance.theme);
    }
    if (themeMode_ != nullptr) {
        themeMode_->setCurrentIndex(std::max(0, themeMode_->findData(theme)));
    }
    if (animations_ != nullptr) {
        animations_->setCurrentIndex(std::max(0, animations_->findData(static_cast<int>(appearance.motion))));
    }
    if (language_ != nullptr) {
        language_->setCurrentIndex(std::max(0, language_->findData(QString::fromStdString(appearance.language))));
    }
    if (startMinimized_ != nullptr) {
        startMinimized_->setChecked(appearance.start_minimized);
        notifications_->setChecked(appearance.notifications);
        closeToTray_->setChecked(appearance.close_to_tray);
    }
    fillingAppearance_ = false;
}

void SettingsPage::setStartWithWindows(bool on) {
    fillingAppearance_ = true;
    if (startWithWindows_ != nullptr) {
        startWithWindows_->setChecked(on);
    }
    fillingAppearance_ = false;
}

void SettingsPage::chooseAppearance(const core::Preferences& appearance) {
    setAppearance(appearance);  // the tiles and the list show the same choice
    emit appearanceChanged(appearance);
}

void SettingsPage::showLastBackup(bool animate) {
    if (lastBackup_ == nullptr) {
        return;
    }
    const std::int64_t at = settings_.last_backup_at;
    if (animate) {
        crossFade(lastBackup_);  // a new backup: the line fades to its new text
    }
    const bool done = at > 0;
    lastBackupIcon_->setPixmap(iconPixmap(done ? "circle-check" : "info",
                                          QColor(done ? palette::kSuccess : palette::kTextMuted), 14));
    if (!done) {
        lastBackupText_->setText(Text::tr("No backup yet. Keep one away from this PC, in case the disk fails."));
        return;
    }
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    lastBackupText_->setText(QString(Text::tr("Last backup: %1 (%2)"))
                                 .arg(timeAgo(at, now),
                                      QLocale().toString(QDateTime::fromSecsSinceEpoch(at), Text::tr("d MMM yyyy, HH:mm"))));
}
}  // namespace vault::ui
