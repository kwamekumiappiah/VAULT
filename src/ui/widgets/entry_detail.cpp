#include "ui/widgets/entry_detail.h"

#include <QButtonGroup>
#include <QDateTime>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLocale>
#include <QLabel>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <algorithm>

#include "core/url.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/widgets/overlay_scroll_bar.h"
#include "ui/palette.h"
#include "ui/widgets/countdown_bar.h"
#include "ui/widgets/detail_welcome.h"
#include "ui/widgets/item_banner.h"
#include "ui/widgets/elided_label.h"
#include "ui/widgets/entry_icon_label.h"

namespace vault::ui {

namespace {

const char* const kPasswordMask = "••••••••••••";
constexpr int kRevealMs = 30'000;
constexpr int kCopiedFeedbackMs = 1'500;
constexpr int kMonogramSide = 56;
constexpr int kFieldIcon = 18;
constexpr int kButtonIcon = 16;
constexpr int kStarCanvas = 26;     // the header star is drawn in a square this big
constexpr int kStarSide = 18;       // its normal size inside that square
constexpr qreal kStarPop = 1.4;     // it grows to this when (un)starred, then settles

QToolButton* makeIconButton(const char* iconName, const QString& tooltip, QWidget* parent,
                            const char* objectName = "fieldButton") {
    auto* button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setIcon(icon(iconName, QColor(palette::kTextSecondary), kButtonIcon));
    button->setIconSize(QSize(kButtonIcon, kButtonIcon));
    button->setFixedSize(32, 32);
    button->setToolTip(tooltip);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

// One field card: [icon]  Caption         [buttons]
//                         value
struct FieldCard {
    QFrame* frame = nullptr;
    QVBoxLayout* values = nullptr;   // add the value widget(s) here
    QHBoxLayout* buttons = nullptr;  // add the action buttons here
};

FieldCard makeFieldCard(const char* iconName, const QString& caption, QWidget* parent) {
    FieldCard card;
    card.frame = new QFrame(parent);
    card.frame->setObjectName("fieldCard");
    auto* iconLabel = new QLabel(card.frame);
    iconLabel->setPixmap(iconPixmap(iconName, QColor(palette::kTextSecondary), kFieldIcon));
    iconLabel->setFixedWidth(kFieldIcon + 6);
    auto* captionLabel = new QLabel(caption, card.frame);
    captionLabel->setObjectName("fieldName");
    card.values = new QVBoxLayout;
    card.values->setSpacing(3);
    card.values->addWidget(captionLabel);
    card.buttons = new QHBoxLayout;
    card.buttons->setSpacing(4);
    auto* row = new QHBoxLayout(card.frame);
    row->setContentsMargins(14, 10, 10, 10);
    row->setSpacing(12);
    row->addWidget(iconLabel, 0, Qt::AlignVCenter);
    row->addLayout(card.values, 1);
    row->addLayout(card.buttons);
    return card;
}

// A value that may be long: it takes the room it gets and never widens the panel.
// One line; a value too long for the card ends in "..." (hover for the whole of it).
ElidedLabel* makeValue(QWidget* parent, const char* objectName = "fieldValue") {
    auto* label = new ElidedLabel(QString(), parent);
    label->setObjectName(objectName);
    return label;
}

// "Nov 30, 2026, 6:14 PM": the date as in the design, the time in the PC's own clock format
// (Windows' short time setting: "6:14 PM" on a 12-hour clock, "18:14" on a 24-hour one).
QString formatTime(std::int64_t seconds) {
    if (seconds <= 0) {
        return QStringLiteral("Never");
    }
    const QDateTime when = QDateTime::fromSecsSinceEpoch(seconds);
    return QStringLiteral("%1, %2").arg(when.toString(QStringLiteral("MMM d, yyyy")),
                                        QLocale::system().toString(when.time(), QLocale::ShortFormat));
}

// The header's star at `scale` (1 = normal), centred in a fixed square so the button
// never changes size while it pops.
QPixmap starIcon(bool filled, qreal scale, qreal ratio) {
    QPixmap pixmap(QSize(kStarCanvas, kStarCanvas) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    const qreal side = kStarSide * scale;
    const qreal offset = (kStarCanvas - side) / 2;
    paintStar(painter, QRectF(offset, offset, side, side), filled,
              QColor(filled ? palette::kFavorite : palette::kTextSecondary));
    return pixmap;
}

}  // namespace

// The footer's two dates as two equal labelled columns with a thin divider between them:
//   Created                 |  Last updated
//   May 14, 2026, 6:14 PM   |  May 18, 2026, 9:02 AM
// It keeps this shape at every width (nothing snaps onto another line); a value that ever
// doesn't fit ends in "..." and shows in full on hover.
class FooterDates : public QWidget {
public:
    explicit FooterDates(QWidget* parent) : QWidget(parent) {
        auto* columns = new QHBoxLayout(this);
        columns->setContentsMargins(0, 0, 0, 0);
        columns->setSpacing(16);
        created_ = addColumn("Created", columns);
        auto* divider = new QFrame(this);
        divider->setObjectName("footerDivider");
        divider->setFixedSize(1, 28);
        columns->addWidget(divider, 0, Qt::AlignVCenter);
        updated_ = addColumn("Last updated", columns);
    }
    void setDates(const QString& created, const QString& updated) {
        created_->setText(created);
        updated_->setText(updated);
        created_->update();
        updated_->update();
    }
    void clear() {
        created_->clear();
        updated_->clear();
    }

private:
    QLabel* addColumn(const QString& caption, QHBoxLayout* columns) {
        auto* column = new QWidget(this);
        auto* lines = new QVBoxLayout(column);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(2);
        auto* title = new QLabel(caption, column);
        title->setObjectName("footerCaption");
        auto* value = new ElidedLabel(QString(), column);
        value->setObjectName("footerValue");
        lines->addWidget(title);
        lines->addWidget(value);
        columns->addWidget(column, 1);  // equal halves: the divider sits in the middle
        return value;
    }

    QLabel* created_ = nullptr;
    QLabel* updated_ = nullptr;
};

EntryDetail::EntryDetail(QWidget* parent) : QWidget(parent) {
    stack_ = new QStackedWidget(this);

    welcome_ = new DetailWelcome(stack_);

    content_ = new QWidget(stack_);

    // --- Header: monogram, title, description, actions, straight on the item's banner (W3) ---
    auto* header = new QFrame(content_);
    header->setObjectName("detailHeader");
    header_ = header;
    monogram_ = new EntryIconLabel(kMonogramSide, header);
    // Shortened with "..." as it is painted, at the width it has then: never at a width it had a
    // moment ago (which once left a long title as "S..." until another item was chosen).
    title_ = new ElidedLabel(QString(), header);
    title_->setObjectName("detailTitle");
    subtitle_ = new ElidedLabel(QString(), header);
    subtitle_->setObjectName("detailSubtitle");
    auto* names = new QVBoxLayout;
    names->setSpacing(2);
    names->addStretch();
    names->addWidget(title_);
    names->addWidget(subtitle_);
    names->addStretch();

    auto* actions = new QFrame(header);
    actions->setObjectName("actionBar");
    favorite_ = makeIconButton("star", "Add to favorites", actions, "actionButton");
    favorite_->setIconSize(QSize(kStarCanvas, kStarCanvas));
    QToolButton* edit = makeIconButton("pencil", "Edit (Ctrl+E)", actions, "actionButton");
    QToolButton* remove = makeIconButton("trash", "Delete (Del)", actions, "actionButton");
    remove->setIcon(icon("trash", QColor(palette::kDanger), kButtonIcon));
    auto* actionsLayout = new QHBoxLayout(actions);
    actionsLayout->setContentsMargins(4, 4, 4, 4);
    actionsLayout->setSpacing(2);
    for (QToolButton* button : {favorite_, edit, remove}) {
        button->setFixedSize(34, 34);
        actionsLayout->addWidget(button);
    }
    connect(edit, &QToolButton::clicked, this, &EntryDetail::editRequested);
    connect(remove, &QToolButton::clicked, this, &EntryDetail::deleteRequested);

    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(16, 14, 14, 14);
    headerLayout->setSpacing(14);
    headerLayout->addWidget(monogram_);
    headerLayout->addLayout(names, 1);
    headerLayout->addWidget(actions, 0, Qt::AlignVCenter);

    favoritePop_ = new QVariantAnimation(this);
    favoritePop_->setDuration(motion::kEmphasis);
    favoritePop_->setStartValue(1.0);
    favoritePop_->setKeyValueAt(0.4, kStarPop);
    favoritePop_->setEndValue(1.0);
    connect(favoritePop_, &QVariantAnimation::valueChanged, this, [this](const QVariant& scale) {
        favorite_->setIcon(QIcon(starIcon(isFavorite_, scale.toReal(), devicePixelRatioF())));
    });

    // --- Tabs, with an underline that slides to the chosen one ---
    tabBar_ = new QWidget(content_);
    tabBar_->setObjectName("detailTabs");
    auto* tabRow = new QHBoxLayout(tabBar_);
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(4);
    tabs_ = new QButtonGroup(this);
    struct TabSpec { const char* icon; const char* text; };
    const TabSpec specs[] = {{"file-text", "Details"}, {"shield-check", "Security"}, {"activity", "Activity"},
                             {"sticky-note", "Notes"}};
    for (int i = 0; i < 4; ++i) {
        auto* tab = new QPushButton(specs[i].text, tabBar_);
        tab->setObjectName("detailTab");
        tab->setCheckable(true);
        tab->setIcon(icon(specs[i].icon, QColor(palette::kTextSecondary), kButtonIcon));
        tab->setIconSize(QSize(kButtonIcon, kButtonIcon));
        tab->setCursor(Qt::PointingHandCursor);
        tab->setFocusPolicy(Qt::TabFocus);
        tabs_->addButton(tab, i);
        tabRow->addWidget(tab, 1);
    }
    auto* tabLine = new QFrame(tabBar_);  // the thin line under all tabs
    tabLine->setObjectName("tabLine");
    tabLine->setFixedHeight(1);
    underline_ = new QWidget(tabBar_);
    underline_->setObjectName("tabUnderline");
    underline_->setAttribute(Qt::WA_StyledBackground);
    underlineSlide_ = new QPropertyAnimation(underline_, "geometry", this);
    underlineSlide_->setDuration(motion::kNormal);
    underlineSlide_->setEasingCurve(motion::easing());
    tabBar_->setFixedHeight(42);
    connect(tabs_, &QButtonGroup::idClicked, this, [this](int index) { showTab(index, true); });
    // The line sits at the bottom of the tab bar; tabs and underline are placed in moveUnderline().
    tabLine->setGeometry(0, 41, 4000, 1);

    // --- Details page: field cards ---
    auto* detailsPage = new QWidget;
    auto* fields = new QVBoxLayout(detailsPage);
    fields->setContentsMargins(0, 2, 4, 2);
    fields->setSpacing(10);

    FieldCard website = makeFieldCard("link", "Website / App", detailsPage);
    url_ = makeValue(website.frame, "linkValue");
    website.values->addWidget(url_);
    openUrl_ = makeIconButton("external-link", "Open in your browser", website.frame);
    copyUrl_ = makeIconButton("copy", "Copy website", website.frame);
    website.buttons->addWidget(openUrl_);
    website.buttons->addWidget(copyUrl_);

    FieldCard user = makeFieldCard("user", "Username", detailsPage);
    username_ = makeValue(user.frame);
    user.values->addWidget(username_);
    copyUsername_ = makeIconButton("copy", "Copy username", user.frame);
    user.buttons->addWidget(copyUsername_);

    FieldCard pass = makeFieldCard("lock", "Password", detailsPage);
    ElidedLabel* passwordValue = makeValue(pass.frame, "passwordValue");  // monospace font
    passwordValue->setShowsFullTextTip(false);  // a long revealed password is never put in a tooltip
    password_ = passwordValue;  // copy only via the Copy button
    pass.values->addWidget(password_);
    revealBar_ = new CountdownBar(pass.frame);
    revealBar_->setFixedSize(60, 4);
    revealBar_->setToolTip("Hides automatically");
    revealBar_->hide();
    showPassword_ = makeIconButton("eye", "Show password", pass.frame);
    copyPassword_ = makeIconButton("copy", "Copy password", pass.frame);
    pass.buttons->addWidget(revealBar_, 0, Qt::AlignVCenter);
    pass.buttons->addWidget(showPassword_);
    pass.buttons->addWidget(copyPassword_);

    FieldCard category = makeFieldCard("tag", "Category", detailsPage);
    categoryChip_ = new QFrame(category.frame);
    categoryChip_->setObjectName("categoryChip");
    categoryIcon_ = new QLabel(categoryChip_);
    categoryName_ = new QLabel(categoryChip_);
    auto* chipLayout = new QHBoxLayout(categoryChip_);
    chipLayout->setContentsMargins(10, 4, 12, 4);
    chipLayout->setSpacing(6);
    chipLayout->addWidget(categoryIcon_);
    chipLayout->addWidget(categoryName_);
    noCategory_ = new QLabel("No category", category.frame);
    noCategory_->setObjectName("hint");
    auto* chipRow = new QHBoxLayout;
    chipRow->addWidget(categoryChip_);
    chipRow->addWidget(noCategory_);
    chipRow->addStretch();
    category.values->addLayout(chipRow);

    FieldCard tags = makeFieldCard("tags", "Tags", detailsPage);
    tagBox_ = new QWidget(tags.frame);
    tagLayout_ = new QHBoxLayout(tagBox_);
    tagLayout_->setContentsMargins(0, 0, 0, 0);
    tagLayout_->setSpacing(6);
    tags.values->addWidget(tagBox_);

    for (QFrame* card : {website.frame, user.frame, pass.frame, category.frame, tags.frame}) {
        fields->addWidget(card);
    }
    fields->addStretch();

    auto* detailsScroll = new QScrollArea;
    detailsScroll->setObjectName("detailScroll");
    detailsScroll->setWidget(detailsPage);
    detailsScroll->setWidgetResizable(true);
    detailsScroll->setFrameShape(QFrame::NoFrame);
    detailsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    roundScrollCorners(detailsScroll, QMargins(0, 0, 4, 0), 12);  // the field cards' corners

    // --- Security page (until the Security milestone) ---
    auto* securityPage = new QWidget;
    auto* securityLayout = new QVBoxLayout(securityPage);
    FieldCard later = makeFieldCard("shield-check", "Password health", securityPage);
    auto* laterText = new QLabel("Strength and reuse checks for this password arrive with the Security page "
                                 "(after M10).", later.frame);
    laterText->setObjectName("hint");
    laterText->setWordWrap(true);
    later.values->addWidget(laterText);
    securityLayout->setContentsMargins(0, 2, 4, 2);
    securityLayout->addWidget(later.frame);
    securityLayout->addStretch();

    // --- Activity page: the times VAULT knows ---
    auto* activityPage = new QWidget;
    auto* activityLayout = new QVBoxLayout(activityPage);
    activityLayout->setContentsMargins(0, 2, 4, 2);
    activityLayout->setSpacing(10);
    auto addTime = [activityPage, activityLayout](const char* iconName, const QString& caption) {
        FieldCard card = makeFieldCard(iconName, caption, activityPage);
        QLabel* value = makeValue(card.frame);
        card.values->addWidget(value);
        activityLayout->addWidget(card.frame);
        return value;
    };
    createdAt_ = addTime("calendar", "Created");
    updatedAt_ = addTime("pencil", "Last changed");
    usedAt_ = addTime("clock", "Last used (copied, revealed or opened)");
    auto* activityNote = new QLabel("A full history of changes arrives later.", activityPage);
    activityNote->setObjectName("hint");
    activityLayout->addWidget(activityNote);
    activityLayout->addStretch();

    // --- Notes page ---
    auto* notesPage = new QWidget;
    auto* notesLayout = new QVBoxLayout(notesPage);
    notesLayout->setContentsMargins(0, 2, 4, 2);
    FieldCard noteCard = makeFieldCard("sticky-note", "Notes", notesPage);
    notes_ = new QPlainTextEdit(noteCard.frame);
    notes_->setObjectName("noteView");
    notes_->setReadOnly(true);  // can still be selected and copied
    notes_->setUndoRedoEnabled(false);
    notes_->setFrameShape(QFrame::NoFrame);
    notes_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    notes_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);  // a very long word wraps too
    notes_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    notes_->setPlaceholderText("No notes for this credential.");
    notes_->document()->setDocumentMargin(0);  // lines up with the "Notes" caption above
    notes_->setTabChangesFocus(true);
    new OverlayScrollBar(notes_, noteCard.frame);  // the thin bar that fades in, as in the other lists
    noteCard.values->addWidget(notes_, 1);
    notesLayout->addWidget(noteCard.frame, 1);  // the card fills the page; long notes scroll inside it
    auto* noteRow = static_cast<QHBoxLayout*>(noteCard.frame->layout());
    noteRow->setAlignment(noteRow->itemAt(0)->widget(), Qt::AlignTop);  // the icon beside "Notes", not halfway down

    pages_ = new QStackedWidget(content_);
    pages_->addWidget(detailsScroll);
    pages_->addWidget(securityPage);
    pages_->addWidget(activityPage);
    pages_->addWidget(notesPage);

    // --- Footer: created / updated ---
    auto* footer = new QFrame(content_);
    footer->setObjectName("detailFooter");
    footer_ = new FooterDates(footer);
    auto* footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(16, 10, 16, 10);
    footerLayout->setSpacing(8);
    footerLayout->addWidget(footer_, 1);

    auto* contentLayout = new QVBoxLayout(content_);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(14);
    contentLayout->addWidget(header);
    contentLayout->addWidget(tabBar_);
    contentLayout->addWidget(pages_, 1);
    contentLayout->addWidget(footer);

    stack_->addWidget(welcome_);
    stack_->addWidget(content_);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(18, 18, 18, 18);
    outer->addWidget(stack_);

    // The banner (W3): across the whole top of the card, under everything (placeBanner).
    banner_ = new ItemBanner(this);
    banner_->lower();

    // --- Password reveal: one clock for the bar and the hiding ---
    revealAnimation_ = new QPropertyAnimation(revealBar_, "fraction", this);
    revealAnimation_->setEasingCurve(QEasingCurve::Linear);
    revealAnimation_->setStartValue(qreal(1));
    revealAnimation_->setEndValue(qreal(0));
    revealAnimation_->setDuration(kRevealMs);
    connect(revealAnimation_, &QPropertyAnimation::finished, this, &EntryDetail::hidePassword);

    connect(copyUsername_, &QToolButton::clicked, this, [this] {
        flashCopied(copyUsername_);
        emit copyUsernameRequested();
    });
    connect(copyPassword_, &QToolButton::clicked, this, [this] {
        flashCopied(copyPassword_);
        emit copyPasswordRequested();
    });
    connect(copyUrl_, &QToolButton::clicked, this, [this] {
        flashCopied(copyUrl_);
        emit copyUrlRequested();
    });
    connect(openUrl_, &QToolButton::clicked, this, &EntryDetail::openUrlRequested);
    connect(showPassword_, &QToolButton::clicked, this, [this] {
        if (revealed_) {
            hidePassword();
        } else {
            emit revealPasswordRequested();
        }
    });
    connect(favorite_, &QToolButton::clicked, this, &EntryDetail::favoriteToggleRequested);

    tabs_->button(0)->setChecked(true);
    clear();
}

void EntryDetail::showEntry(const core::Entry& entry, const QString& categoryName, const QString& categoryIcon) {
    const bool sameEntry = entry.id == shownId_ && stack_->currentWidget() == content_;
    if (!sameEntry) {
        if (shownId_ != 0) {
            crossFade(content_);  // the old entry fades into the new one (the card colour)
        }
        hidePassword();  // a newly selected entry always starts hidden
    }
    shownId_ = entry.id;
    hasPassword_ = entry.has_password;
    if (!revealed_) {
        password_->setText(hasPassword_ ? QString(kPasswordMask) : QString("(none)"));
    }

    const QString title = QString::fromStdString(entry.title);
    monogram_->setEntry(title, QString::fromStdString(entry.url));  // the site's icon, or the letter tile
    banner_->setEntry(title, QString::fromStdString(entry.url));    // its banner
    fullTitle_ = title;
    fitTitle();
    subtitle_->setText(QString::fromStdString(entry.subtitle));
    subtitle_->setVisible(!entry.subtitle.empty());
    setFavorite(entry.favorite, sameEntry && entry.favorite != isFavorite_);

    const QString url = QString::fromStdString(entry.url);
    url_->setText(url.isEmpty() ? QString("No website") : url);
    url_->setToolTip(url);
    const bool openable = core::is_openable_web_url(entry.url);
    openUrl_->setEnabled(openable);
    openUrl_->setToolTip(openable ? QString("Open in your browser")
                                  : QString("Only web addresses (http:// or https://) can be opened"));
    copyUrl_->setEnabled(!entry.url.empty());
    // No username: says so, in the muted colour (QLabel#fieldValue[empty="true"]).
    const bool noUsername = entry.username.empty();
    username_->setText(noUsername ? QString("(no username)") : QString::fromStdString(entry.username));
    if (username_->property("empty").toBool() != noUsername) {
        username_->setProperty("empty", noUsername);
        username_->style()->unpolish(username_);
        username_->style()->polish(username_);
    }
    copyUsername_->setEnabled(!entry.username.empty());
    copyPassword_->setEnabled(hasPassword_);
    showPassword_->setEnabled(hasPassword_);

    // No category: the same "Uncategorized" pill (inbox icon) the list shows.
    const bool none = categoryName.isEmpty();
    categoryChip_->setVisible(true);
    noCategory_->setVisible(false);
    categoryName_->setText(none ? QString("Uncategorized") : categoryName);
    categoryIcon_->setPixmap(iconPixmap(none ? QString("inbox") : categoryIcon.isEmpty() ? QString("folder") : categoryIcon,
                                        QColor(palette::kColorSky), 14));
    setTags(entry.tags);

    createdAt_->setText(formatTime(entry.created_at));
    updatedAt_->setText(formatTime(entry.updated_at));
    usedAt_->setText(formatTime(entry.last_used_at));
    notes_->setPlainText(QString::fromStdString(entry.notes));  // empty: the placeholder says so
    footer_->setDates(formatTime(entry.created_at), formatTime(entry.updated_at));

    stack_->setCurrentWidget(content_);
    moveUnderline(false);
    QTimer::singleShot(0, this, [this] { placeBanner(); });  // after the header has its size
}

void EntryDetail::setTags(const std::vector<std::string>& tags) {
    while (QLayoutItem* item = tagLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (tags.empty()) {
        auto* none = new QLabel("No tags", tagBox_);
        none->setObjectName("hint");
        tagLayout_->addWidget(none);
    }
    for (const std::string& tag : tags) {
        auto* pill = new QLabel(QString::fromStdString(tag), tagBox_);
        pill->setObjectName("tagPill");
        tagLayout_->addWidget(pill);
    }
    auto* add = new QToolButton(tagBox_);
    add->setObjectName("addTag");
    add->setText("+ Add tag");
    add->setToolTip("Add a tag");
    add->setCursor(Qt::PointingHandCursor);
    connect(add, &QToolButton::clicked, this, &EntryDetail::addTagRequested);
    tagLayout_->addWidget(add);
    tagLayout_->addStretch();
}

void EntryDetail::setFavorite(bool favorite, bool animate) {
    isFavorite_ = favorite;
    favorite_->setToolTip(favorite ? "Remove from favorites" : "Add to favorites");
    if (animate && motion::enabled()) {
        favoritePop_->stop();
        favoritePop_->start();
    } else {
        favoritePop_->stop();
        favorite_->setIcon(QIcon(starIcon(favorite, 1.0, devicePixelRatioF())));
    }
}

void EntryDetail::showTab(int index, bool animate) {
    pages_->setCurrentIndex(index);
    tabs_->button(index)->setChecked(true);
    moveUnderline(animate);
}

void EntryDetail::moveUnderline(bool animate) {
    QAbstractButton* tab = tabs_->checkedButton();
    if (tab == nullptr) {
        return;
    }
    // The underline sits under the chosen tab's label, at the bottom of the tab bar.
    const QRect target(tab->x() + 6, tabBar_->height() - 3, tab->width() - 12, 3);
    underline_->raise();
    if (animate && motion::enabled() && isVisible()) {
        underlineSlide_->stop();
        underlineSlide_->setStartValue(underline_->geometry());
        underlineSlide_->setEndValue(target);
        underlineSlide_->start();
    } else {
        underlineSlide_->stop();
        underline_->setGeometry(target);
    }
}

void EntryDetail::fitTitle() {
    title_->setText(fullTitle_);  // the label shortens it itself, as it paints (ElidedLabel)
}

void EntryDetail::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] { fitTitle(); });  // while hidden, the header had no real width
    QTimer::singleShot(0, this, [this] { placeBanner(); });
}

void EntryDetail::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    QTimer::singleShot(0, this, [this] { fitTitle(); });  // after the header has its new size
    QTimer::singleShot(0, this, [this] { moveUnderline(false); });  // after the tabs have their new sizes
    QTimer::singleShot(0, this, [this] { placeBanner(); });
}

void EntryDetail::placeBanner() {
    // From the card's top edge to a little below the header, the card's full width.
    const int headerBottom = header_->mapTo(this, QPoint(0, header_->height())).y();
    banner_->setGeometry(0, 0, width(), headerBottom + ItemBanner::kFadeBelow);
    banner_->lower();
}

void EntryDetail::revealPassword(const QString& password) {
    password_->setText(password);
    revealed_ = true;
    showPassword_->setIcon(icon("eye-off", QColor(palette::kTextSecondary), kButtonIcon));
    showPassword_->setToolTip("Hide password");
    revealAnimation_->stop();
    if (revealMs_ > 0) {
        revealAnimation_->setDuration(revealMs_);
        revealBar_->show();
        revealAnimation_->start();
    } else {
        revealBar_->hide();  // no time limit: it stays until hidden, switching apps or locking
    }
}

void EntryDetail::setRevealSeconds(int seconds) {
    revealMs_ = std::max(0, seconds) * 1000;
}

void EntryDetail::hidePassword() {
    revealAnimation_->stop();  // stop() does not emit finished, so this can't loop
    revealBar_->hide();
    revealed_ = false;
    password_->setText(hasPassword_ ? QString(kPasswordMask) : QString("(none)"));
    showPassword_->setIcon(icon("eye", QColor(palette::kTextSecondary), kButtonIcon));
    showPassword_->setToolTip("Show password");
}

void EntryDetail::clear() {
    shownId_ = 0;
    hasPassword_ = false;
    hidePassword();  // stops any pending reveal
    password_->clear();
    monogram_->clearEntry();
    banner_->clearEntry();
    title_->clear();
    subtitle_->clear();
    url_->clear();
    url_->setToolTip(QString());
    username_->clear();
    categoryName_->clear();
    setTags({});
    createdAt_->clear();
    updatedAt_->clear();
    usedAt_->clear();
    notes_->clear();
    footer_->clear();
    setFavorite(false, false);
    stack_->setCurrentWidget(welcome_);
}

void EntryDetail::flashCopied(QToolButton* button) {
    // A green tick for a moment. The timer is tied to the button, so it is cancelled
    // automatically if the button is destroyed first.
    button->setIcon(icon("check", QColor(palette::kSuccess), kButtonIcon));
    QTimer::singleShot(kCopiedFeedbackMs, button,
                       [button] { button->setIcon(icon("copy", QColor(palette::kTextSecondary), kButtonIcon)); });
}

}  // namespace vault::ui
