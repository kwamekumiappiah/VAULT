#include "ui/widgets/tag_input.h"
#include "ui/text.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMouseEvent>
#include <QScrollArea>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <algorithm>

#include "core/entry_edit.h"
#include "core/text_rules.h"
#include "ui/icons.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kPad = 6;          // inside the field's border
constexpr int kGap = 6;          // between pills
constexpr int kRowHeight = 28;   // a pill's height
constexpr int kMinInputWidth = 120;
constexpr int kSuggestionPad = 8;      // inside the suggestion panel
constexpr int kMaxSuggestionRows = 4;  // more: the panel scrolls

QString messageFor(core::TagProblem problem) {
    switch (problem) {
    case core::TagProblem::None:
    case core::TagProblem::Empty:
        return {};
    case core::TagProblem::TooLong:
        return QString(Text::tr("Use %1 characters or fewer for a tag.")).arg(core::kMaxTagLength);
    case core::TagProblem::NoLetters:
        return QString(Text::tr("A tag needs at least one letter or number."));
    case core::TagProblem::Duplicate:
        return QString(Text::tr("This credential already has that tag."));
    case core::TagProblem::TooMany:
        return QString(Text::tr("A credential can have up to %1 tags.")).arg(core::kMaxTags);
    }
    return {};
}

}  // namespace

TagInput::TagInput(QWidget* parent) : QFrame(parent) {
    setObjectName("tagInput");
    setCursor(Qt::IBeamCursor);
    input_ = new QLineEdit(this);
    input_->setObjectName("tagInputBox");
    input_->setPlaceholderText(Text::tr("Add a tag, then press Enter"));
    input_->setMaxLength(static_cast<int>(core::kMaxTagLength) + 16);  // room to see "too long"
    input_->setFixedHeight(kRowHeight);
    input_->installEventFilter(this);
    connect(input_, &QLineEdit::textEdited, this, [this](const QString& text) {
        if (text.endsWith(',')) {  // a comma also adds the tag
            input_->setText(text.left(text.size() - 1));
            commitTyped();
            return;
        }
        checkTyped();
        updateSuggestions();
    });
    relayout();
}

void TagInput::setTags(const std::vector<std::string>& tags) {
    tags_ = tags;
    rebuildPills();
}

void TagInput::setKnownTags(const std::vector<std::string>& known) {
    known_ = known;
}

void TagInput::clearAll() {
    tags_.clear();
    known_.clear();
    input_->clear();
    setInvalid(false);
    hideSuggestions();
    rebuildPills();
}

void TagInput::focusInput() {
    input_->setFocus();
}

bool TagInput::commitTyped() {
    const std::string typed = core::trim(input_->text().toStdString());
    if (typed.empty()) {
        input_->clear();
        return true;
    }
    return addTag(typed);
}

bool TagInput::addTag(const std::string& tag) {
    const core::TagProblem why = core::validate_tag(tag, tags_);
    if (why != core::TagProblem::None) {
        emit problem(messageFor(why), true);
        return false;
    }
    tags_.push_back(core::trim(tag));
    input_->clear();
    setInvalid(false);
    rebuildPills();
    emit problem({}, false);
    emit changed();
    updateSuggestions();  // the one just added drops out of the list
    return true;
}

void TagInput::removeTag(int index) {
    if (index < 0 || index >= static_cast<int>(tags_.size())) {
        return;
    }
    tags_.erase(tags_.begin() + index);
    rebuildPills();
    input_->setFocus();
    emit problem({}, false);
    emit changed();
    updateSuggestions();
}

void TagInput::checkTyped() {
    const std::size_t length = core::utf8_length(core::trim(input_->text().toStdString()));
    const bool tooLong = length > core::kMaxTagLength;
    setInvalid(tooLong);
    emit problem(tooLong ? QString(Text::tr("Use %1 characters or fewer for a tag (%2 now).")).arg(core::kMaxTagLength).arg(length)
                         : QString(),
                 false);
}

void TagInput::setInvalid(bool invalid) {
    if (property("invalid").toBool() == invalid) {
        return;
    }
    setProperty("invalid", invalid);
    style()->unpolish(this);
    style()->polish(this);
}

void TagInput::updateSuggestions() {
    if (!input_->hasFocus() || !input_->isVisible() || parentWidget() == nullptr) {
        hideSuggestions();
        return;
    }
    if (suggestions_ == nullptr) {
        // A child of the form (not a separate window), so it scrolls along with the field.
        suggestions_ = new QScrollArea(parentWidget());
        suggestions_->setObjectName("tagSuggestions");
        suggestions_->setFocusPolicy(Qt::NoFocus);  // clicking it keeps the typing in the box
        suggestions_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        suggestions_->setFrameShape(QFrame::NoFrame);
        suggestionContent_ = new QWidget;
        suggestionContent_->setObjectName("tagSuggestionContent");
        suggestions_->setWidget(suggestionContent_);
    }
    // The old pills go once this event is over (one of them may be the one just clicked).
    for (QPushButton* pill : suggestionPills_) {
        pill->hide();
        pill->deleteLater();
    }
    suggestionPills_.clear();
    current_ = -1;

    const std::string typed = core::trim(input_->text().toStdString());
    const std::vector<std::string> matches = core::suggest_tags(known_, typed, tags_);
    auto addPill = [this](const QString& text, const QString& tag, bool isNew) {
        auto* pill = new QPushButton(text, suggestionContent_);
        pill->setObjectName(isNew ? "suggestionNew" : "suggestionPill");
        pill->setFocusPolicy(Qt::NoFocus);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setFixedHeight(kRowHeight);
        pill->setProperty("tag", tag);
        if (isNew) {
            pill->setIcon(icon("plus", QColor(palette::kColorSky), 12));
            pill->setIconSize(QSize(12, 12));
        }
        // Added once the click is over: adding refreshes the panel, deleting its pills.
        connect(pill, &QPushButton::clicked, this, [this, tag] {
            QTimer::singleShot(0, this, [this, tag] {
                input_->setFocus();
                addTag(tag.toStdString());
            });
        });
        pill->show();
        suggestionPills_.push_back(pill);
    };
    for (const std::string& tag : matches) {
        addPill(QString::fromStdString(tag), QString::fromStdString(tag), false);
    }
    // Nothing used yet is spelled like this: offer it as a new tag.
    const bool exact = std::any_of(matches.begin(), matches.end(), [&typed](const std::string& tag) {
        return core::ascii_lower(tag) == core::ascii_lower(typed);
    });
    if (!typed.empty() && !exact && core::validate_tag(typed, tags_) == core::TagProblem::None) {
        addPill(QString(Text::tr("Add \"%1\"")).arg(QString::fromStdString(typed)), QString::fromStdString(typed), true);
    }
    if (suggestionPills_.isEmpty() || tags_.size() >= core::kMaxTags) {
        hideSuggestions();
        return;
    }
    placeSuggestions();
    suggestions_->show();
    suggestions_->raise();
    // In a scrolling form: scroll so the whole panel can be seen, not cut off at the bottom.
    for (QWidget* up = parentWidget(); up != nullptr; up = up->parentWidget()) {
        if (auto* scroll = qobject_cast<QScrollArea*>(up); scroll != nullptr && scroll != suggestions_) {
            scroll->ensureWidgetVisible(suggestions_, 0, 8);
            break;
        }
    }
}

void TagInput::layoutSuggestions() {
    if (suggestions_ == nullptr) {
        return;
    }
    // Room inside the panel; leave a lane on the right for the scrollbar when it may appear.
    const int right = width() - kSuggestionPad - 10;
    int x = kSuggestionPad;
    int y = kSuggestionPad;
    int rows = 1;
    for (QPushButton* pill : suggestionPills_) {
        const int w = std::min(pill->sizeHint().width(), right - kSuggestionPad);
        if (x > kSuggestionPad && x + w > right) {  // doesn't fit: next row
            x = kSuggestionPad;
            y += kRowHeight + kGap;
            ++rows;
        }
        pill->setGeometry(x, y, w, kRowHeight);
        x += w + kGap;
    }
    const int contentHeight = y + kRowHeight + kSuggestionPad;
    suggestionContent_->setFixedSize(width(), contentHeight);
    const int shownRows = std::min(rows, kMaxSuggestionRows);
    // + 2: the panel's 1 px outline at the top and bottom.
    const int panelHeight = kSuggestionPad * 2 + shownRows * kRowHeight + (shownRows - 1) * kGap + 2;
    suggestions_->setFixedHeight(panelHeight);
}

void TagInput::placeSuggestions() {
    if (suggestions_ == nullptr) {
        return;
    }
    suggestions_->setFixedWidth(width());
    layoutSuggestions();
    suggestions_->move(x(), y() + height() + 4);
}

void TagInput::hideSuggestions() {
    if (suggestions_ != nullptr) {
        suggestions_->hide();
    }
    current_ = -1;
}

void TagInput::setCurrent(int index) {
    for (int i = 0; i < suggestionPills_.size(); ++i) {
        QPushButton* pill = suggestionPills_[i];
        const bool on = i == index;
        if (pill->property("current").toBool() != on) {
            pill->setProperty("current", on);
            pill->style()->unpolish(pill);
            pill->style()->polish(pill);
        }
    }
    current_ = index;
    if (index >= 0 && index < suggestionPills_.size()) {
        suggestions_->ensureWidgetVisible(suggestionPills_[index], 0, kSuggestionPad);
    }
}

QString TagInput::currentSuggestion() const {
    return current_ >= 0 && current_ < suggestionPills_.size() ? suggestionPills_[current_]->property("tag").toString()
                                                              : QString();
}

void TagInput::rebuildPills() {
    qDeleteAll(pills_);
    pills_.clear();
    for (int i = 0; i < static_cast<int>(tags_.size()); ++i) {
        auto* pill = new QFrame(this);
        pill->setObjectName("tagChip");
        pill->setCursor(Qt::ArrowCursor);
        auto* text = new QLabel(QString::fromStdString(tags_[i]), pill);
        auto* remove = new QToolButton(pill);
        remove->setObjectName("tagRemove");
        remove->setIcon(icon("x", QColor(palette::kTextSecondary), 12));
        remove->setIconSize(QSize(12, 12));
        remove->setFixedSize(18, 18);
        remove->setCursor(Qt::PointingHandCursor);
        remove->setToolTip(Text::tr("Remove this tag"));
        remove->setFocusPolicy(Qt::NoFocus);
        auto* layout = new QHBoxLayout(pill);
        layout->setContentsMargins(10, 0, 4, 0);
        layout->setSpacing(4);
        layout->addWidget(text);
        layout->addWidget(remove);
        pill->setFixedHeight(kRowHeight);
        pill->adjustSize();
        // Removed once the click is over: removing rebuilds the pills, deleting this button.
        connect(remove, &QToolButton::clicked, this, [this, i] { QTimer::singleShot(0, this, [this, i] { removeTag(i); }); });
        pill->show();
        pills_.push_back(pill);
    }
    input_->setVisible(tags_.size() < core::kMaxTags);  // full: no box to type in
    relayout();
}

void TagInput::relayout() {
    const int right = width() - kPad;
    int x = kPad;
    int y = kPad;
    for (QWidget* pill : pills_) {
        const int w = pill->sizeHint().width();
        if (x > kPad && x + w > right) {  // doesn't fit: next row
            x = kPad;
            y += kRowHeight + kGap;
        }
        pill->setGeometry(x, y, w, kRowHeight);
        x += w + kGap;
    }
    if (input_->isVisibleTo(this)) {
        if (x > kPad && right - x < kMinInputWidth) {
            x = kPad;
            y += kRowHeight + kGap;
        }
        input_->setGeometry(x, y, std::max(40, right - x), kRowHeight);
    }
    setFixedHeight(y + kRowHeight + kPad);
    if (suggestions_ != nullptr && suggestions_->isVisible()) {
        placeSuggestions();  // the field grew or shrank
    }
}

void TagInput::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    relayout();
}

void TagInput::hideEvent(QHideEvent* event) {
    hideSuggestions();
    QFrame::hideEvent(event);
}

bool TagInput::eventFilter(QObject* watched, QEvent* event) {
    if (watched == input_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool listShown = suggestions_ != nullptr && suggestions_->isVisible();
        switch (key->key()) {
        case Qt::Key_Backspace:
            if (input_->text().isEmpty() && !tags_.empty()) {
                removeTag(static_cast<int>(tags_.size()) - 1);
                return true;
            }
            break;
        case Qt::Key_Down:
        case Qt::Key_Up:
            if (listShown && !suggestionPills_.isEmpty()) {
                const int count = static_cast<int>(suggestionPills_.size());
                const int next = key->key() == Qt::Key_Down ? (current_ + 1) % count
                                                            : (current_ <= 0 ? count - 1 : current_ - 1);
                setCurrent(next);
                return true;
            }
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            // A highlighted suggestion, else what was typed. (The editor's Enter-to-save stays
            // off here: Enter in the tags box only ever adds a tag.)
            if (listShown && !currentSuggestion().isEmpty()) {
                addTag(currentSuggestion().toStdString());
            } else {
                commitTyped();
            }
            return true;
        case Qt::Key_Escape:
            if (listShown) {  // first Esc closes the panel; the next one reaches the editor
                hideSuggestions();
                return true;
            }
            break;
        default:
            break;
        }
    }
    if (watched == input_ && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        const bool in = event->type() == QEvent::FocusIn;
        setProperty("focused", in);
        style()->unpolish(this);  // the field's outline follows the box's focus
        style()->polish(this);
        if (in) {
            updateSuggestions();
        } else {
            hideSuggestions();
        }
    }
    return QFrame::eventFilter(watched, event);
}

void TagInput::mousePressEvent(QMouseEvent* event) {
    input_->setFocus();
    QFrame::mousePressEvent(event);
}

}  // namespace vault::ui
