#include "ui/widgets/search_options.h"
#include "ui/text.h"

#include <QApplication>
#include <QButtonGroup>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <string>
#include <vector>

#include "core/search.h"
#include "ui/motion.h"
#include "ui/widgets/flow_box.h"

namespace vault::ui {

namespace {

constexpr int kMinWidth = 440;  // px
constexpr int kDrop = 12;       // px: it drops this far into place while fading in
constexpr int kGap = 8;         // px between the search box and the panel
constexpr int kMargin = 12;     // px kept free at the window's edges

// The fields "Search in" offers: (what in: takes, what the pill says), in ranking order.
// (Marked for translation here, translated where shown: Text::tr(name).)
const std::vector<std::pair<core::SearchField, const char*>> kFields = {
    {core::SearchField::Title, QT_TRANSLATE_NOOP("Text", "Title")},
    {core::SearchField::Subtitle, QT_TRANSLATE_NOOP("Text", "Description")},
    {core::SearchField::Website, QT_TRANSLATE_NOOP("Text", "Website")},
    {core::SearchField::Username, QT_TRANSLATE_NOOP("Text", "Username")},
    {core::SearchField::Tags, QT_TRANSLATE_NOOP("Text", "Tags")},
    {core::SearchField::Category, QT_TRANSLATE_NOOP("Text", "Category")},
    {core::SearchField::Notes, QT_TRANSLATE_NOOP("Text", "Notes")},
};

QLabel* caption(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName("optionLabel");
    return label;
}

// A label above its control, as one block.
QWidget* labelled(const QString& text, QWidget* control, QWidget* parent) {
    auto* block = new QWidget(parent);
    auto* lines = new QVBoxLayout(block);
    lines->setContentsMargins(0, 0, 0, 0);
    lines->setSpacing(6);
    lines->addWidget(caption(text, block));
    control->setParent(block);
    lines->addWidget(control);
    return block;
}

std::vector<std::string> spaceSeparated(const QString& text) {
    std::vector<std::string> values;
    for (const QString& part : text.split(' ', Qt::SkipEmptyParts)) {
        values.push_back(part.toStdString());
    }
    return values;
}

std::vector<std::string> checkedValues(const QList<QPushButton*>& pills) {
    std::vector<std::string> values;
    for (const QPushButton* pill : pills) {
        if (pill->isChecked()) {
            values.push_back(pill->property("value").toString().toStdString());
        }
    }
    return values;
}

}  // namespace

SearchOptions::SearchOptions(QWidget* window) : QFrame(window) {
    setObjectName("searchOptions");
    hide();

    body_ = new QWidget;
    body_->setObjectName("optionsBody");
    auto* fields = new QVBoxLayout(body_);
    fields->setContentsMargins(0, 0, 6, 0);
    fields->setSpacing(14);

    words_ = new QLineEdit;
    words_->setPlaceholderText(Text::tr("e.g. bank login"));
    fields->addWidget(labelled(Text::tr("Has the words"), words_, body_));
    without_ = new QLineEdit;
    without_->setPlaceholderText(Text::tr("Leave out credentials with these words"));
    fields->addWidget(labelled(Text::tr("Doesn't have"), without_, body_));

    auto* pair = new QHBoxLayout;
    pair->setSpacing(12);
    site_ = new QLineEdit;
    site_->setPlaceholderText(Text::tr("e.g. example.com"));
    user_ = new QLineEdit;
    user_->setPlaceholderText(Text::tr("e.g. demo_user"));
    pair->addWidget(labelled(Text::tr("Website"), site_, body_), 1);
    pair->addWidget(labelled(Text::tr("Username"), user_, body_), 1);
    fields->addLayout(pair);
    for (QLineEdit* edit : {words_, without_, site_, user_}) {
        edit->setClearButtonEnabled(true);
        connect(edit, &QLineEdit::returnPressed, this, [this] { emit searchRequested(searchText()); });
    }

    // Category and Tags: one pill per name in the vault (filled in when it opens).
    const auto pillsSection = [this, fields](const QString& title, FlowBox*& box, QLabel*& none, const QString& empty) {
        auto* holder = new QWidget(body_);
        auto* lines = new QVBoxLayout(holder);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(6);
        lines->addWidget(caption(title, holder));
        box = new FlowBox(holder, 6);
        lines->addWidget(box);
        none = new QLabel(empty, holder);
        none->setObjectName("optionHint");
        lines->addWidget(none);
        fields->addWidget(holder);
    };
    pillsSection(Text::tr("Category (any of these)"), categoryBox_, noCategories_, Text::tr("No categories yet"));
    pillsSection(Text::tr("Tags (any of these)"), tagBox_, noTags_, Text::tr("No tags yet"));

    // Show only: Favorites, and what is missing.
    {
        auto* holder = new QWidget(body_);
        auto* lines = new QVBoxLayout(holder);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(6);
        lines->addWidget(caption(Text::tr("Show only"), holder));
        auto* box = new FlowBox(holder, 6);
        favorites_ = addPill(box, Text::tr("Favorites"), "fav");
        missingPills_ << addPill(box, Text::tr("No password"), "password") << addPill(box, Text::tr("No website"), "website")
                      << addPill(box, Text::tr("No category"), "category");
        lines->addWidget(box);
        fields->addWidget(holder);
    }

    // Updated: one choice.
    {
        auto* holder = new QWidget(body_);
        auto* lines = new QVBoxLayout(holder);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(6);
        lines->addWidget(caption(Text::tr("Last changed"), holder));
        auto* box = new FlowBox(holder, 6);
        updatedGroup_ = new QButtonGroup(this);
        updatedGroup_->setExclusive(true);
        for (const auto& [value, label] : std::vector<std::pair<QString, QString>>{
                 {"", Text::tr("Any time")}, {"7d", Text::tr("Last 7 days")}, {"30d", Text::tr("Last 30 days")}, {QStringLiteral(">1y"), Text::tr("Older than a year")}}) {
            QPushButton* pill = addPill(box, label, value);
            updatedGroup_->addButton(pill);
            updatedPills_ << pill;
        }
        lines->addWidget(box);
        fields->addWidget(holder);
    }

    // Search in: the fields the words are looked for in (none = all of them).
    {
        auto* holder = new QWidget(body_);
        auto* lines = new QVBoxLayout(holder);
        lines->setContentsMargins(0, 0, 0, 0);
        lines->setSpacing(6);
        lines->addWidget(caption(Text::tr("Look for the words only in (none = everywhere, never passwords)"), holder));
        auto* box = new FlowBox(holder, 6);
        for (const auto& [field, label] : kFields) {
            fieldPills_ << addPill(box, Text::tr(label), QString::fromStdString(core::field_name(field)));
        }
        lines->addWidget(box);
        fields->addWidget(holder);
    }
    fields->addStretch(1);

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("optionsScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setWidget(body_);

    buttons_ = new QWidget(this);
    auto* row = new QHBoxLayout(buttons_);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    auto* clear = new QPushButton(Text::tr("Clear"), buttons_);
    clear->setToolTip(Text::tr("Empty every field (the search changes only when you press Search)"));
    auto* search = new QPushButton(Text::tr("Search"), buttons_);
    search->setObjectName("primaryButton");
    search->setDefault(true);
    for (QPushButton* button : {clear, search}) {
        button->setCursor(Qt::PointingHandCursor);
    }
    connect(clear, &QPushButton::clicked, this, &SearchOptions::clearFields);
    connect(search, &QPushButton::clicked, this, [this] { emit searchRequested(searchText()); });
    row->addStretch(1);
    row->addWidget(clear);
    row->addWidget(search);

    auto* title = new QLabel(Text::tr("Search options"), this);
    title->setObjectName("optionsTitle");

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 12, 16);
    layout->setSpacing(14);
    layout->addWidget(title);
    layout->addWidget(scroll_, 1);
    layout->addWidget(buttons_);

    // Fades in while dropping into place (kNormal: a larger panel than a dropdown).
    auto* fade = new QGraphicsOpacityEffect(this);
    fade->setOpacity(1.0);
    setGraphicsEffect(fade);
    opening_ = new QVariantAnimation(this);
    opening_->setDuration(motion::kNormal);
    opening_->setEasingCurve(motion::easing());
    opening_->setStartValue(0.0);
    opening_->setEndValue(1.0);
    connect(opening_, &QVariantAnimation::valueChanged, this, [this, fade](const QVariant& value) {
        const qreal t = value.toReal();
        fade->setOpacity(t);
        move(x(), targetY_ - static_cast<int>(kDrop * (1.0 - t)));
    });
}

QPushButton* SearchOptions::addPill(FlowBox* box, const QString& label, const QString& value) {
    auto* pill = new QPushButton(label);
    pill->setObjectName("optionPill");
    pill->setCheckable(true);
    pill->setCursor(Qt::PointingHandCursor);
    pill->setFixedHeight(28);  // radius 14: fully round ends
    pill->setProperty("value", value);
    pill->setToolTip(label.size() > 24 ? label : QString());
    box->add(pill);
    return pill;
}

void SearchOptions::setPills(FlowBox* box, QList<QPushButton*>& pills, QLabel* none, const QStringList& names) {
    box->clear();  // deletes the old pills
    pills.clear();
    for (const QString& name : names) {
        // A long name is cut short with "..."; the full name shows on hover.
        const QString shown = name.size() > 24 ? name.left(23) + QChar(0x2026) : name;
        QPushButton* pill = addPill(box, shown, name);
        pill->setToolTip(shown == name ? QString() : name);
        pill->show();
        pills << pill;
    }
    none->setVisible(names.isEmpty());
}

void SearchOptions::open(QWidget* anchor, QWidget* toggle, const QString& searchText,
                         const QStringList& categories, const QStringList& tags) {
    anchor_ = anchor;
    toggle_ = toggle;
    setPills(categoryBox_, categoryPills_, noCategories_, categories);
    setPills(tagBox_, tagPills_, noTags_, tags);
    fillFrom(searchText);

    raise();
    show();
    place();
    QTimer::singleShot(0, this, [this] { place(); });  // again once the wrapping pills know their height
    qApp->installEventFilter(this);
    words_->setFocus();
    words_->selectAll();

    auto* fade = static_cast<QGraphicsOpacityEffect*>(graphicsEffect());
    opening_->stop();
    if (motion::enabled()) {
        fade->setOpacity(0.0);
        move(x(), targetY_ - kDrop);
        opening_->start();
    } else {
        fade->setOpacity(1.0);
    }
}

void SearchOptions::dismiss() {
    if (!isVisible()) {
        return;
    }
    qApp->removeEventFilter(this);
    opening_->stop();
    hide();
    if (anchor_ && anchor_->window()->isActiveWindow()) {
        anchor_->setFocus();
    }
}

void SearchOptions::clearFields() {
    for (QLineEdit* edit : {words_, without_, site_, user_}) {
        edit->clear();
    }
    for (const QList<QPushButton*>* group : {&categoryPills_, &tagPills_, &missingPills_, &fieldPills_}) {
        for (QPushButton* pill : *group) {
            pill->setChecked(false);
        }
    }
    favorites_->setChecked(false);
    updatedPills_.first()->setChecked(true);  // Any time
}

void SearchOptions::fillFrom(const QString& text) {
    clearFields();
    const std::string typed = text.toStdString();
    // Words and -words keep their spelling as typed; every filter goes to its own field.
    QStringList words;
    QStringList without;
    for (const std::string& token : core::search_tokens(typed)) {
        if (core::without_filters(token) != token) {
            continue;  // a filter
        }
        const QString word = QString::fromStdString(token);
        if (word.size() > 1 && word.startsWith('-')) {
            without << word.mid(1);
        } else {
            words << word;
        }
    }
    words_->setText(words.join(' '));
    without_->setText(without.join(' '));

    const core::SearchQuery query = core::parse_search(typed);
    QStringList sites;
    for (const std::u32string& site : query.sites) {
        sites << QString::fromStdU32String(site);
    }
    site_->setText(sites.join(' '));
    QStringList users;
    for (const std::u32string& user : query.users) {
        users << QString::fromStdU32String(user);
    }
    user_->setText(users.join(' '));

    const auto chosen = [](const std::vector<std::vector<std::u32string>>& groups, const QString& name) {
        const std::u32string folded = core::fold(name.toStdString());
        return std::any_of(groups.begin(), groups.end(), [&folded](const std::vector<std::u32string>& group) {
            return std::find(group.begin(), group.end(), folded) != group.end();
        });
    };
    for (QPushButton* pill : categoryPills_) {
        pill->setChecked(chosen(query.categories, pill->property("value").toString()));
    }
    for (QPushButton* pill : tagPills_) {
        pill->setChecked(chosen(query.tags, pill->property("value").toString()));
    }
    favorites_->setChecked(query.favorites_only);
    missingPills_[0]->setChecked(query.without_password);
    missingPills_[1]->setChecked(query.without_website);
    missingPills_[2]->setChecked(query.without_category);
    const int updated = query.updated == core::UpdatedWithin::Last7Days      ? 1
                        : query.updated == core::UpdatedWithin::Last30Days    ? 2
                        : query.updated == core::UpdatedWithin::OlderThanYear ? 3
                                                                              : 0;
    updatedPills_[updated]->setChecked(true);
    for (int i = 0; i < fieldPills_.size(); ++i) {
        fieldPills_[i]->setChecked(!query.fields.empty() && query.searches(kFields[static_cast<std::size_t>(i)].first));
    }
}

QString SearchOptions::searchText() const {
    std::string text = words_->text().trimmed().toStdString();
    for (const QString& word : without_->text().split(' ', Qt::SkipEmptyParts)) {
        text += " -" + (word.startsWith('-') ? word.mid(1) : word).toStdString();
    }
    // Each field replaces whatever filter of its kind the words box may hold.
    text = core::set_filter(text, "site", spaceSeparated(site_->text()), false);
    text = core::set_filter(text, "user", spaceSeparated(user_->text()), false);
    text = core::set_filter(text, "cat", checkedValues(categoryPills_), true);
    text = core::set_filter(text, "tag", checkedValues(tagPills_), true);
    text = core::set_switch(text, "is:fav", favorites_->isChecked());
    text = core::set_switch(text, "no:password", missingPills_[0]->isChecked());
    text = core::set_switch(text, "no:website", missingPills_[1]->isChecked());
    text = core::set_switch(text, "no:category", missingPills_[2]->isChecked());
    std::vector<std::string> updated;
    for (const QPushButton* pill : updatedPills_) {
        if (pill->isChecked() && !pill->property("value").toString().isEmpty()) {
            updated.push_back(pill->property("value").toString().toStdString());
        }
    }
    text = core::set_filter(text, "updated", updated, true);
    text = core::set_filter(text, "in", checkedValues(fieldPills_), false);
    return QString::fromStdString(text);
}

void SearchOptions::place() {
    QWidget* host = parentWidget();
    if (host == nullptr || !anchor_ || !isVisible()) {
        return;
    }
    const QPoint below = anchor_->mapTo(host, QPoint(0, anchor_->height() + kGap));
    const int width = std::min(std::max(kMinWidth, anchor_->width()), host->width() - 2 * kMargin);
    const int x = std::clamp(below.x(), kMargin, std::max(kMargin, host->width() - width - kMargin));
    targetY_ = below.y();
    // Tall enough for everything, up to the window's bottom edge (then the fields scroll).
    resize(width, height());
    body_->layout()->activate();
    const QMargins m = layout()->contentsMargins();
    const int wanted = m.top() + m.bottom() + 2 * layout()->spacing() + 24 /* title */ +
                       body_->sizeHint().height() + buttons_->sizeHint().height();
    const int room = host->height() - targetY_ - kMargin;
    setGeometry(x, opening_->state() == QAbstractAnimation::Running ? y() : targetY_, width,
                std::max(160, std::min(wanted, room)));
}

void SearchOptions::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        dismiss();
        return;
    }
    QFrame::keyPressEvent(event);
}

bool SearchOptions::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* widget = static_cast<QWidget*>(watched);
        // A click inside, or in a menu opened from one of its fields (e.g. a right-click menu).
        const bool inside = widget == this || isAncestorOf(widget) || widget->window()->windowType() == Qt::Popup;
        if (!inside) {
            const QPoint at = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
            const bool onToggle = toggle_ && toggle_->rect().contains(toggle_->mapFromGlobal(at));
            dismiss();
            return onToggle;  // its own button only closes it (it doesn't reopen)
        }
    }
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape &&
        watched->isWidgetType() && isAncestorOf(static_cast<QWidget*>(watched))) {
        dismiss();  // Esc in one of its fields
        return true;
    }
    if (event->type() == QEvent::Resize && watched == window()) {
        place();  // stays under the search box, within the window
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace vault::ui
