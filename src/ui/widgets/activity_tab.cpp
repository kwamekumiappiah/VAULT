#include "ui/widgets/activity_tab.h"
#include "ui/text.h"

#include <QDateTime>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "core/vault_stats.h"  // time_ago
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/elided_label.h"
#include "ui/widgets/field_card.h"

namespace vault::ui {

namespace {

using core::history::Event;
using core::history::EventKind;

const char* const kMask = "••••••••••••";
constexpr int kIcon = 16;

// "Edited the title and notes" (the fields' names, never what they hold).
QString editedText(std::uint32_t fields) {
    namespace h = core::history;
    QStringList names;
    for (const auto& [bit, name] : {std::pair{h::kTitle, "title"}, std::pair{h::kSubtitle, "description"},
                                    std::pair{h::kUsername, "username"}, std::pair{h::kWebsite, "website"},
                                    std::pair{h::kNotes, "notes"}, std::pair{h::kTags, "tags"}}) {
        if ((fields & bit) != 0) {
            names << name;
        }
    }
    if (names.isEmpty()) {
        return Text::tr("Edited");
    }
    const QString last = names.takeLast();
    return names.isEmpty() ? QString(Text::tr("Edited the %1")).arg(last) : QString(Text::tr("Edited the %1 and %2")).arg(names.join(", "), last);
}

struct Look {
    QString text;
    const char* icon;
    const char* const* colour;
};

Look lookOf(const Event& event) {
    switch (event.kind) {
        case EventKind::Edited: return {editedText(event.fields), "pencil", &palette::kColorSky};
        case EventKind::PasswordAdded: return {Text::tr("Password added"), "key-round", &palette::kSuccess};
        case EventKind::PasswordChanged: return {Text::tr("Password changed"), "rotate-ccw-key", &palette::kSuccess};
        case EventKind::PasswordRemoved: return {Text::tr("Password removed"), "trash", &palette::kWarning};
        case EventKind::Moved: return {Text::tr("Moved to another category"), "folder", &palette::kColorSky};
        case EventKind::Favourited: return {Text::tr("Added to favourites"), "star", &palette::kFavorite};
        case EventKind::Unfavourited: return {Text::tr("Removed from favourites"), "star", &palette::kTextMuted};
        case EventKind::CopiedUsername: return {Text::tr("Username copied"), "copy", &palette::kTextSecondary};
        case EventKind::CopiedPassword: return {Text::tr("Password copied"), "copy", &palette::kTextSecondary};
        case EventKind::Revealed: return {Text::tr("Password shown"), "eye", &palette::kTextSecondary};
        case EventKind::OpenedWebsite: return {Text::tr("Website opened"), "external-link", &palette::kTextSecondary};
    }
    return {Text::tr("Changed"), "pencil", &palette::kTextSecondary};
}

// One line: [icon] what happened ................ 3 days ago (the full time on hover)
QWidget* eventRow(const QString& text, const char* iconName, const char* colour, std::int64_t at, QWidget* parent) {
    auto* row = new QWidget(parent);
    auto* line = new QHBoxLayout(row);
    line->setContentsMargins(0, 3, 0, 3);
    line->setSpacing(10);
    auto* mark = new QLabel(row);
    mark->setPixmap(iconPixmap(iconName, QColor(colour), kIcon));
    auto* what = new ElidedLabel(text, row);
    what->setObjectName("fieldValue");
    auto* when = new QLabel(timeAgo(at, QDateTime::currentSecsSinceEpoch()), row);
    when->setObjectName("hint");
    row->setToolTip(formatTime(at));
    line->addWidget(mark);
    line->addWidget(what, 1);
    line->addWidget(when);
    return row;
}

void clearLayout(QVBoxLayout* layout) {
    while (QLayoutItem* item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

}  // namespace

ActivityTab::ActivityTab(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 2, 4, 2);
    layout->setSpacing(10);

    // The three times, in one card.
    FieldCard times = makeFieldCard("calendar", Text::tr("Times"), this);
    auto addTime = [&times](const QString& caption) {
        auto* line = new QHBoxLayout;
        auto* name = new QLabel(caption, times.frame);
        name->setObjectName("hint");
        auto* value = makeValue(times.frame);
        line->addWidget(name);
        line->addWidget(value, 1);
        times.values->addLayout(line);
        return static_cast<QLabel*>(value);
    };
    created_ = addTime(Text::tr("Created:"));
    updated_ = addTime(Text::tr("Last changed:"));
    used_ = addTime(Text::tr("Last used:"));
    used_->setToolTip(Text::tr("Copied, shown or opened"));
    layout->addWidget(times.frame);

    // The timeline.
    FieldCard history = makeFieldCard("activity", Text::tr("History"), this);
    timeline_ = new QWidget(history.frame);
    timelineLayout_ = new QVBoxLayout(timeline_);
    timelineLayout_->setContentsMargins(0, 2, 0, 0);
    timelineLayout_->setSpacing(0);
    history.values->addWidget(timeline_);
    clearHistory_ = new QPushButton(Text::tr("Clear history"), history.frame);
    clearHistory_->setObjectName("securityLink");
    clearHistory_->setCursor(Qt::PointingHandCursor);
    clearHistory_->setToolTip(Text::tr("Deletes this credential's history and its previous passwords"));
    connect(clearHistory_, &QPushButton::clicked, this, &ActivityTab::clearHistoryRequested);
    // On the caption's line, not in a column of its own: the times below reach the card's right edge.
    QWidget* caption = history.values->takeAt(0)->widget();
    auto* captionLine = new QHBoxLayout;
    captionLine->setContentsMargins(0, 0, 0, 0);
    captionLine->addWidget(caption);
    captionLine->addStretch(1);
    captionLine->addWidget(clearHistory_);
    history.values->insertLayout(0, captionLine);
    layout->addWidget(history.frame);

    // Previous passwords.
    FieldCard old = makeFieldCard("rotate-ccw-key", Text::tr("Previous passwords"), this);
    oldCard_ = old.frame;
    auto* oldHost = new QWidget(old.frame);
    oldLayout_ = new QVBoxLayout(oldHost);
    oldLayout_->setContentsMargins(0, 2, 0, 0);
    oldLayout_->setSpacing(2);
    oldNote_ = new QLabel(old.frame);
    oldNote_->setObjectName("hint");
    oldNote_->setWordWrap(true);
    old.values->addWidget(oldHost);
    old.values->addWidget(oldNote_);
    layout->addWidget(old.frame);
    layout->addStretch(1);

    hideTimer_ = new QTimer(this);
    hideTimer_->setSingleShot(true);
    connect(hideTimer_, &QTimer::timeout, this, &ActivityTab::hideOldPasswords);
}

void ActivityTab::showActivity(const Times& times, const std::vector<Event>& events,
                               const std::vector<std::int64_t>& oldPasswordDates, bool keepsOldPasswords, bool animate) {
    hideOldPasswords();
    created_->setText(formatTime(times.created));
    updated_->setText(formatTime(times.updated));
    used_->setText(formatTime(times.used));

    // Timeline: newest first, its creation last.
    clearLayout(timelineLayout_);
    for (const Event& event : events) {
        const Look look = lookOf(event);
        timelineLayout_->addWidget(eventRow(look.text, look.icon, *look.colour, event.at, timeline_));
    }
    if (times.created > 0) {
        timelineLayout_->addWidget(eventRow(Text::tr("Created"), "plus", palette::kColorPrimary, times.created, timeline_));
    }
    if (events.empty()) {
        auto* none = new QLabel(Text::tr("Nothing else yet. Changes, copies and visits show here."), timeline_);
        none->setObjectName("hint");
        none->setWordWrap(true);
        timelineLayout_->addWidget(none);
    }
    clearHistory_->setVisible(!events.empty() || !oldPasswordDates.empty());
    if (animate && motion::enabled()) {  // a newly chosen credential: its timeline fades in
        auto* effect = new QGraphicsOpacityEffect(timeline_);
        effect->setOpacity(0.0);
        timeline_->setGraphicsEffect(effect);
        auto* fade = new QPropertyAnimation(effect, "opacity", effect);
        fade->setDuration(motion::kNormal);
        fade->setEasingCurve(motion::easing());
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        connect(fade, &QPropertyAnimation::finished, timeline_, [this] { timeline_->setGraphicsEffect(nullptr); });
        fade->start();
    }

    // Previous passwords: masked, each with reveal and copy.
    clearLayout(oldLayout_);
    oldValues_.clear();
    oldReveals_.clear();
    for (std::size_t i = 0; i < oldPasswordDates.size(); ++i) {
        auto* row = new QWidget;
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(8);
        auto* value = new ElidedLabel(kMask, row);
        value->setObjectName("passwordValue");
        value->setShowsFullTextTip(false);  // a revealed password never goes in a tooltip
        value->setFont(monoFont());
        auto* when = new QLabel(Text::tr("replaced %1").arg(timeAgo(oldPasswordDates[i], QDateTime::currentSecsSinceEpoch())),
                                row);
        when->setObjectName("hint");
        when->setToolTip(formatTime(oldPasswordDates[i]));
        auto button = [row](const char* iconName, const QString& tip) {
            auto* b = new QToolButton(row);
            b->setObjectName("fieldButton");
            b->setIcon(icon(iconName, QColor(palette::kTextSecondary), kIcon));
            b->setIconSize(QSize(kIcon, kIcon));
            b->setFixedSize(28, 28);
            b->setToolTip(tip);
            b->setCursor(Qt::PointingHandCursor);
            return b;
        };
        QToolButton* reveal = button("eye", Text::tr("Show"));
        QToolButton* copy = button("copy", Text::tr("Copy (cleared from the clipboard after the Settings time)"));
        connect(reveal, &QToolButton::clicked, this, [this, i] {
            if (i < oldValues_.size() && oldValues_[i]->text() != kMask) {
                hideOldPasswords();
            } else {
                emit revealOldPasswordRequested(i);
            }
        });
        connect(copy, &QToolButton::clicked, this, [this, i] { emit copyOldPasswordRequested(i); });
        line->addWidget(value, 1);
        line->addWidget(when);
        line->addWidget(reveal);
        line->addWidget(copy);
        oldLayout_->addWidget(row);
        oldValues_.push_back(value);
        oldReveals_.push_back(reveal);
    }
    oldNote_->setText(!keepsOldPasswords ? QString(Text::tr("Keeping previous passwords is off (Settings > Security)."))
                      : oldPasswordDates.empty()
                          ? QString(Text::tr("None yet. When you change this password, the old one is kept here (the last %1)."))
                                .arg(core::history::kMaxOldPasswords)
                          : QString(Text::tr("The last %1 are kept, encrypted like the current one."))
                                .arg(core::history::kMaxOldPasswords));
}

void ActivityTab::clear() {
    hideOldPasswords();
    clearLayout(timelineLayout_);
    clearLayout(oldLayout_);
    oldValues_.clear();
    oldReveals_.clear();
    for (QLabel* label : {created_, updated_, used_, oldNote_}) {
        label->clear();
    }
}

void ActivityTab::revealOldPassword(std::size_t index, const QString& password) {
    hideOldPasswords();  // one at a time
    if (index >= oldValues_.size()) {
        return;
    }
    oldValues_[index]->setText(password);
    oldReveals_[index]->setIcon(icon("eye-off", QColor(palette::kTextSecondary), kIcon));
    oldReveals_[index]->setToolTip(Text::tr("Hide"));
    if (revealMs_ > 0) {
        hideTimer_->start(revealMs_);
    }
}

void ActivityTab::hideOldPasswords() {
    hideTimer_->stop();
    for (std::size_t i = 0; i < oldValues_.size(); ++i) {
        if (oldValues_[i]->text() != kMask) {
            oldValues_[i]->setText(kMask);  // the shown text is replaced (QString frees it)
            oldReveals_[i]->setIcon(icon("eye", QColor(palette::kTextSecondary), kIcon));
            oldReveals_[i]->setToolTip(Text::tr("Show"));
        }
    }
}

void ActivityTab::setRevealSeconds(int seconds) { revealMs_ = seconds * 1000; }

}  // namespace vault::ui
