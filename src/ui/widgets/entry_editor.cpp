#include "ui/widgets/entry_editor.h"
#include "ui/text.h"

#include <QComboBox>
#include <QCompleter>
#include <QGraphicsOpacityEffect>
#include <QLocale>
#include <QPropertyAnimation>
#include <QStringListModel>
#include <QTimer>
#include <QAbstractItemView>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>

#include "core/password_basics.h"
#include "core/password_generator.h"
#include "core/text_rules.h"
#include "core/url.h"
#include "ui/icons.h"
#include "ui/generator_support.h"
#include "ui/widgets/generator_popover.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/widgets/entry_icon_label.h"
#include "ui/widgets/flow_box.h"
#include "ui/widgets/tag_input.h"

namespace vault::ui {

namespace {

// A few words for the label beside the strength bar.
QString findingLabel(core::StrengthFinding finding) {
    switch (finding) {
    case core::StrengthFinding::CommonPassword: return Text::tr("common password");
    case core::StrengthFinding::PersonalInfo: return Text::tr("uses its own name");
    case core::StrengthFinding::DictionaryWord: return Text::tr("common words");
    case core::StrengthFinding::KeyboardPattern: return Text::tr("keyboard pattern");
    case core::StrengthFinding::Sequence: return Text::tr("characters in a row");
    case core::StrengthFinding::Repeat: return "repeats";
    case core::StrengthFinding::Date: return Text::tr("date or year");
    case core::StrengthFinding::TooShort: return Text::tr("too short");
    }
    return {};
}

// What to fix in a website address, in plain words (empty: it's fine).
QString websiteHint(const std::string& typed) {
    const std::string url = core::normalize_website(typed);
    if (!core::is_openable_web_url(url)) {
        return "Remove spaces, and start with https:// or just the address, e.g. github.com.";
    }
    switch (core::host_problem(url)) {
    case core::HostProblem::None:
        return {};
    case core::HostProblem::NoEnding:
        return Text::tr("Add the ending, e.g. .com or .org.");
    case core::HostProblem::EmptyPart:
        return Text::tr("Remove the extra dot (two dots in a row, or a dot at the start or end).");
    case core::HostProblem::PartTooLong:
        return QString(Text::tr("Each part between the dots can have at most %1 characters (an internet rule)."))
            .arg(core::kMaxHostPartLength);
    case core::HostProblem::BadCharacter:
        return Text::tr("Use only letters, numbers and - in the address name (no spaces, _ or other symbols).");
    case core::HostProblem::DashAtEdge:
        return Text::tr("A part of the address can't start or end with -.");
    case core::HostProblem::BadEnding:
        return Text::tr("The ending must be 2 or more letters, e.g. .com or .gh.");
    }
    return {};
}

constexpr qreal kMaskSpacing = 4.0;  // px between the dots of a hidden password

constexpr int kFieldHeight = 40;
constexpr int kMessageHeight = 18;  // a message line is always kept free, so nothing jumps
constexpr qlonglong kNoCategory = -1;

QLabel* makeCaption(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName("editorCaption");
    return label;
}

QLabel* makeMessage(QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setObjectName("fieldError");
    label->setFixedHeight(kMessageHeight);
    return label;
}

// A small filled circle (the "unsaved" dot).
QPixmap dotPixmap(const QColor& colour, int side, qreal ratio) {
    QPixmap pixmap(QSize(side, side) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour);
    painter.drawEllipse(QRectF(0, 0, side, side));
    return pixmap;
}

QLineEdit* makeLine(const QString& placeholder, QWidget* parent) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName("editorField");
    edit->setPlaceholderText(placeholder);
    edit->setFixedHeight(kFieldHeight);
    return edit;
}

}  // namespace

EntryEditor::EntryEditor(QWidget* parent) : QWidget(parent) {
    // --- Header: the heading (with a dot once something changed) and a live preview of the
    // credential as the list will show it ---
    auto* header = new QFrame(this);
    header->setObjectName("detailHeader");
    heading_ = new QLabel(header);
    heading_->setObjectName("detailTitle");
    heading_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    unsavedDot_ = new QLabel(header);
    unsavedDot_->setPixmap(dotPixmap(QColor(palette::kColorSky), 8, devicePixelRatioF()));
    unsavedDot_->setToolTip(Text::tr("Unsaved changes"));
    unsavedDot_->hide();
    auto* headingRow = new QHBoxLayout;
    headingRow->setSpacing(8);
    headingRow->addWidget(heading_, 1);
    headingRow->addWidget(unsavedDot_);

    previewIcon_ = new EntryIconLabel(44, header);
    previewTitle_ = new QLabel(header);
    previewTitle_->setObjectName("editorPreviewTitle");
    previewTitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    previewSubtitle_ = new QLabel(header);
    previewSubtitle_->setObjectName("detailSubtitle");
    previewSubtitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    previewChip_ = new QFrame(header);
    previewChip_->setObjectName("categoryChip");
    previewChipIcon_ = new QLabel(previewChip_);
    previewChipText_ = new QLabel(previewChip_);
    auto* chipLayout = new QHBoxLayout(previewChip_);
    chipLayout->setContentsMargins(8, 3, 10, 3);
    chipLayout->setSpacing(6);
    chipLayout->addWidget(previewChipIcon_);
    chipLayout->addWidget(previewChipText_);
    favoriteButton_ = new QToolButton(header);
    favoriteButton_->setObjectName("fieldButton");
    favoriteButton_->setFixedSize(kFieldHeight, kFieldHeight);
    favoriteButton_->setIconSize(QSize(20, 20));
    favoriteButton_->setCursor(Qt::PointingHandCursor);
    favoriteButton_->setFocusPolicy(Qt::NoFocus);
    auto* previewTexts = new QVBoxLayout;
    previewTexts->setSpacing(2);
    previewTexts->addWidget(previewTitle_);
    previewTexts->addWidget(previewSubtitle_);
    auto* chipRow = new QHBoxLayout;
    chipRow->setContentsMargins(0, 4, 0, 0);
    chipRow->addWidget(previewChip_);
    chipRow->addStretch(1);
    previewTexts->addLayout(chipRow);
    auto* previewRow = new QHBoxLayout;
    previewRow->setSpacing(12);
    previewRow->addWidget(previewIcon_, 0, Qt::AlignTop);
    previewRow->addLayout(previewTexts, 1);
    previewRow->addWidget(favoriteButton_, 0, Qt::AlignTop);

    auto* headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(18, 14, 18, 14);
    headerLayout->setSpacing(12);
    headerLayout->addLayout(headingRow);
    headerLayout->addLayout(previewRow);

    // --- The form, in four groups, in the order people fill it in ---
    auto* form = new QWidget(this);
    form->setObjectName("editorForm");

    url_ = makeLine(Text::tr("e.g. github.com"), form);
    url_->setMaxLength(static_cast<int>(core::kMaxWebsiteLength) + 16);  // room to see "too long"
    urlMessage_ = makeMessage(form);
    urlTimer_ = new QTimer(this);
    urlTimer_->setSingleShot(true);
    urlTimer_->setInterval(400);  // checked once typing pauses, so it doesn't flicker
    username_ = makeLine(Text::tr("Optional"), form);
    username_->setMaxLength(static_cast<int>(core::kMaxUsernameLength) + 16);
    usernameMessage_ = makeMessage(form);
    usernameModel_ = new QStringListModel(this);
    auto* completer = new QCompleter(usernameModel_, this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    completer->setCompletionMode(QCompleter::PopupCompletion);
    completer->setMaxVisibleItems(6);
    completer->popup()->setObjectName("completerPopup");
    username_->setCompleter(completer);

    password_ = makeLine(Text::tr("Optional"), form);
    password_->setObjectName("passwordEdit");
    password_->setMaxLength(static_cast<int>(core::kMaxStoredPasswordLength) + 16);
    password_->setEchoMode(QLineEdit::Password);  // masked; Windows won't copy out of it either
    showPassword_ = new QToolButton(form);
    showPassword_->setObjectName("fieldButton");
    showPassword_->setIconSize(QSize(16, 16));
    setPasswordVisible(false);  // the eye icon, and spaced-out dots from the start
    showPassword_->setFixedSize(kFieldHeight, kFieldHeight);
    showPassword_->setCursor(Qt::PointingHandCursor);
    showPassword_->setFocusPolicy(Qt::NoFocus);
    auto* generate = new QToolButton(form);
    generateButton_ = generate;
    generate->setObjectName("fieldButton");
    generate->setIcon(icon("dices", QColor(palette::kTextSecondary), 16));
    generate->setIconSize(QSize(16, 16));
    generate->setFixedSize(kFieldHeight, kFieldHeight);
    generate->setToolTip(Text::tr("Generate a password"));
    generate->setCursor(Qt::PointingHandCursor);
    generate->setFocusPolicy(Qt::NoFocus);
    connect(generate, &QToolButton::clicked, this, [this] {
        const bool created = generator_ == nullptr;
        if (created) {
            generator_ = new GeneratorPopover(window());
            connect(generator_, &GeneratorPopover::used, this, &EntryEditor::setGeneratedPassword);
            connect(generator_, &GeneratorPopover::moreRequested, this, &EntryEditor::fullGeneratorRequested);
            generator_->onUseMade = [this](const std::string& password, const QString& shape, core::Strength strength) {
                if (madeUsed) {
                    madeUsed(password, shape, strength, currentTitle());
                }
            };
        }
        if (savedRulesSource) {
            generator_->setSavedRules(savedRulesSource());
        }
        if (created) {
            generator_->setDefaults(generatorPreset_, generatorLength_, generatorWords_);
        }
        generator_->open(password_, generateButton_);
    });
    auto* passwordRow = new QHBoxLayout;
    passwordRow->setSpacing(6);
    passwordRow->addWidget(password_, 1);
    passwordRow->addWidget(showPassword_);
    passwordRow->addWidget(generate);
    setPasswordVisible(false);

    // Live strength: the generator's six-segment bar, from the pattern-aware score (M10).
    strengthBar_ = new StrengthBar(form);
    strengthLabel_ = new QLabel(form);
    strengthLabel_->setObjectName("generatorVerdict");
    strengthLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    strengthLabel_->setMinimumWidth(180);
    auto* strengthRow = new QHBoxLayout;
    strengthRow->setContentsMargins(0, 0, 0, 0);
    strengthRow->setSpacing(12);
    strengthRow->addWidget(strengthBar_, 1);
    strengthRow->addWidget(strengthLabel_);
    const QString strengthTip = Text::tr("How many guesses an attacker would need, counting common passwords, words, keyboard "
                                "patterns, sequences, repeats, dates and this credential's own name. Checked on this "
                                "computer only.");
    strengthBar_->setToolTip(strengthTip);
    strengthLabel_->setToolTip(strengthTip);
    strengthHint_ = new QLabel(form);
    strengthHint_->setObjectName("strengthHint");
    strengthHint_->setWordWrap(true);
    strengthHint_->hide();

    // The four basic checks under the strength bar.
    auto* checks = new FlowBox(form, 14);
    const QString checkNames[] = {Text::tr("12+ characters"), Text::tr("Uppercase"), Text::tr("Lowercase"), Text::tr("Numbers & symbols")};
    for (int i = 0; i < 4; ++i) {
        auto* item = new QWidget;
        checkIcons_[i] = new QLabel(item);
        checkIcons_[i]->setFixedSize(16, 16);
        checkTexts_[i] = new QLabel(checkNames[i], item);
        checkTexts_[i]->setObjectName("editorCheck");
        auto* itemLayout = new QHBoxLayout(item);
        itemLayout->setContentsMargins(0, 0, 0, 0);
        itemLayout->setSpacing(5);
        itemLayout->addWidget(checkIcons_[i]);
        itemLayout->addWidget(checkTexts_[i]);
        checks->add(item);
    }
    passwordNote_ = new QLabel(form);
    passwordNote_->setObjectName("fieldNote");
    passwordNote_->setWordWrap(true);
    passwordNote_->setMinimumHeight(kMessageHeight);

    title_ = makeLine(Text::tr("e.g. GitHub"), form);
    title_->setMaxLength(static_cast<int>(core::kMaxTitleLength) + 16);  // room to see "too long"
    titleMessage_ = makeMessage(form);
    subtitle_ = makeLine(Text::tr("Optional, e.g. Code hosting"), form);
    subtitle_->setMaxLength(static_cast<int>(core::kMaxSubtitleLength) + 16);
    subtitleMessage_ = makeMessage(form);

    category_ = new QComboBox(form);
    category_->setObjectName("editorCombo");
    category_->setFixedHeight(kFieldHeight);
    category_->setIconSize(QSize(16, 16));
    tags_ = new TagInput(form);
    tagsMessage_ = makeMessage(form);

    notes_ = new QPlainTextEdit(form);
    notes_->setObjectName("editorNotes");
    notes_->setPlaceholderText(Text::tr("Optional"));
    notes_->setMinimumHeight(110);  // and taller to fill the space left under it
    notes_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);  // a very long word wraps too
    notes_->setTabChangesFocus(true);
    notesCounter_ = new QLabel(form);
    notesCounter_->setObjectName("editorCounter");
    notesCounter_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto* formLayout = new QVBoxLayout(form);
    // The tag suggestions (at most 148 px) open over the Notes box below the tags, so no extra room
    // is needed under Notes.
    formLayout->setContentsMargins(18, 6, 18, 18);
    formLayout->setSpacing(6);
    formLayout->addWidget(makeCaption(Text::tr("Title"), form));
    formLayout->addWidget(title_);
    formLayout->addWidget(titleMessage_);
    formLayout->addWidget(makeCaption(Text::tr("Description"), form));
    formLayout->addWidget(subtitle_);
    formLayout->addWidget(subtitleMessage_);
    formLayout->addWidget(makeCaption(Text::tr("Website"), form));
    formLayout->addWidget(url_);
    formLayout->addWidget(urlMessage_);
    formLayout->addWidget(makeCaption(Text::tr("Username"), form));
    formLayout->addWidget(username_);
    formLayout->addWidget(usernameMessage_);
    formLayout->addWidget(makeCaption(Text::tr("Password"), form));
    formLayout->addLayout(passwordRow);
    formLayout->addSpacing(4);
    formLayout->addLayout(strengthRow);
    formLayout->addWidget(strengthHint_);
    formLayout->addSpacing(2);
    formLayout->addWidget(checks);
    formLayout->addWidget(passwordNote_);
    formLayout->addWidget(makeCaption(Text::tr("Category"), form));
    formLayout->addWidget(category_);
    formLayout->addSpacing(kMessageHeight);
    formLayout->addWidget(makeCaption(Text::tr("Tags"), form));
    formLayout->addWidget(tags_);
    formLayout->addWidget(tagsMessage_);
    auto* notesRow = new QHBoxLayout;
    notesRow->setContentsMargins(0, 0, 0, 0);
    notesRow->addWidget(makeCaption(Text::tr("Notes"), form), 1);
    notesRow->addWidget(notesCounter_);
    formLayout->addLayout(notesRow);
    formLayout->addWidget(notes_, 1);

    // Tab goes through the fields in the order they are shown.
    setTabOrder(title_, subtitle_);
    setTabOrder(subtitle_, url_);
    setTabOrder(url_, username_);
    setTabOrder(username_, password_);
    setTabOrder(password_, category_);

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("detailScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setWidget(form);
    roundScrollCorners(scroll_, QMargins(18, 0, 18, 0), 10);  // the fields' corners, 18 px in

    // --- Footer: the shortcuts, Cancel and Save; under them, where the changes are kept ---
    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    cancel->setAutoDefault(false);
    cancel->setToolTip(Text::tr("Leave without saving (Esc)"));
    saveButton_ = new QPushButton(Text::tr("Save"), this);
    saveButton_->setObjectName("primaryButton");
    saveButton_->setAutoDefault(false);
    saveButton_->setToolTip(Text::tr("Save (Ctrl+S)"));
    auto keycap = [this](const QString& keys) {
        auto* cap = new QLabel(keys, this);
        cap->setObjectName("keycap");
        return cap;
    };
    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(18, 10, 18, 4);
    footer->setSpacing(6);
    // Small key caps, centred on the buttons' line (not stretched to their height).
    footer->addWidget(keycap(Text::tr("Ctrl+S")), 0, Qt::AlignVCenter);
    auto* saveHint = new QLabel("save", this);
    saveHint->setObjectName("editorCheck");
    footer->addWidget(saveHint, 0, Qt::AlignVCenter);
    footer->addSpacing(8);
    footer->addWidget(keycap(Text::tr("Esc")), 0, Qt::AlignVCenter);
    auto* cancelHint = new QLabel("cancel", this);
    cancelHint->setObjectName("editorCheck");
    footer->addWidget(cancelHint, 0, Qt::AlignVCenter);
    footer->addStretch();
    footer->addSpacing(8);
    footer->addWidget(cancel);
    footer->addWidget(saveButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(8);
    layout->addWidget(header);
    layout->addWidget(scroll_, 1);
    layout->addLayout(footer);

    // --- Behaviour ---
    for (QLineEdit* edit : {title_, subtitle_, url_, username_, password_}) {
        connect(edit, &QLineEdit::textEdited, this, &EntryEditor::markDirty);
        connect(edit, &QLineEdit::returnPressed, this, &EntryEditor::saveRequested);  // Enter saves
    }
    connect(title_, &QLineEdit::textEdited, this, [this] { checkLength(title_, titleMessage_, core::kMaxTitleLength); });
    connect(title_, &QLineEdit::textChanged, this, &EntryEditor::updatePreview);
    connect(subtitle_, &QLineEdit::textChanged, this, &EntryEditor::updatePreview);
    connect(category_, qOverload<int>(&QComboBox::currentIndexChanged), this, &EntryEditor::updatePreview);
    connect(password_, &QLineEdit::textChanged, this, &EntryEditor::updatePasswordChecks);
    for (QLineEdit* own : {title_, username_, url_}) {  // the score counts the credential's own words
        connect(own, &QLineEdit::textChanged, this, [this] {
            if (!password_->text().isEmpty()) {
                updatePasswordChecks();
            }
        });
    }
    connect(url_, &QLineEdit::textEdited, urlTimer_, qOverload<>(&QTimer::start));
    connect(url_, &QLineEdit::textChanged, this, [this] { updatePreview(); });  // W2: the site's icon, if VAULT has it
    connect(urlTimer_, &QTimer::timeout, this, &EntryEditor::checkWebsite);
    connect(notes_, &QPlainTextEdit::textChanged, this, &EntryEditor::updateNotesCounter);
    connect(favoriteButton_, &QToolButton::clicked, this, [this] {
        favorite_ = !favorite_;
        updatePreview();
        markDirty();
    });
    connect(subtitle_, &QLineEdit::textEdited, this,
            [this] { checkLength(subtitle_, subtitleMessage_, core::kMaxSubtitleLength); });
    connect(url_, &QLineEdit::textEdited, this, [this] {
        const std::size_t length = core::utf8_length(core::trim(url_->text().toStdString()));
        if (length > core::kMaxWebsiteLength) {  // too long: say so at once (no address check then)
            urlTimer_->stop();
            setUrlState("error", QString(Text::tr("Use %1 characters or fewer (%2 now).")).arg(core::kMaxWebsiteLength).arg(length));
            setInvalid(url_, true);
            return;
        }
        setUrlState(QString(), {});  // checked again once typing pauses
        setInvalid(url_, false);
    });
    connect(username_, &QLineEdit::textEdited, this,
            [this] { checkLength(username_, usernameMessage_, core::kMaxUsernameLength); });
    connect(category_, qOverload<int>(&QComboBox::activated), this, &EntryEditor::markDirty);
    connect(notes_, &QPlainTextEdit::textChanged, this, &EntryEditor::markDirty);
    connect(password_, &QLineEdit::textEdited, this, [this] {
        generated_ = false;  // typed over: no longer the generator's
        updatePasswordNote();
    });
    connect(tags_, &TagInput::changed, this, &EntryEditor::markDirty);
    connect(tags_, &TagInput::problem, this, [this](const QString& message, bool shakeIt) {
        setFieldMessage(tagsMessage_, message);
        if (shakeIt) {
            shake(tags_);
        }
    });
    connect(showPassword_, &QToolButton::clicked, this,
            [this] { setPasswordVisible(password_->echoMode() == QLineEdit::Password); });
    connect(saveButton_, &QPushButton::clicked, this, &EntryEditor::saveRequested);
    connect(cancel, &QPushButton::clicked, this, [this] { emit cancelRequested(false); });
    auto* saveShortcut = new QShortcut(QKeySequence::Save, this);
    saveShortcut->setContext(Qt::WidgetWithChildrenShortcut);  // only while the editor has focus
    connect(saveShortcut, &QShortcut::activated, this, &EntryEditor::saveRequested);
}

void EntryEditor::start(Mode mode, const QString& heading, const core::EntryDraft& draft,
                        const std::vector<core::Category>& categories, const std::vector<std::string>& knownTags,
                        const std::vector<std::string>& knownUsernames) {
    filling_ = true;
    mode_ = mode;
    heading_->setText(heading);
    core::wipe_secret(originalPassword_);
    originalPassword_ = mode == Mode::Edit ? draft.password : std::string();
    generated_ = false;
    favorite_ = draft.favorite;
    QStringList names;
    for (const std::string& name : knownUsernames) {
        names << QString::fromStdString(name);
    }
    usernameModel_->setStringList(names);
    title_->setText(QString::fromStdString(draft.title));
    subtitle_->setText(QString::fromStdString(draft.subtitle));
    url_->setText(QString::fromStdString(draft.url));
    username_->setText(QString::fromStdString(draft.username));
    password_->setText(QString::fromStdString(draft.password));
    setPasswordVisible(false);
    passwordNote_->clear();
    notes_->setPlainText(QString::fromStdString(draft.notes));
    tags_->setTags(draft.tags);
    tags_->setKnownTags(knownTags);

    category_->clear();
    setCategories(categories);
    const int index = draft.category_id ? category_->findData(QVariant::fromValue<qlonglong>(*draft.category_id)) : 0;
    category_->setCurrentIndex(std::max(0, index));

    for (QLabel* message : {titleMessage_, subtitleMessage_, urlMessage_, usernameMessage_, tagsMessage_}) {
        setFieldMessage(message, {});
    }
    for (QWidget* field : {static_cast<QWidget*>(title_), static_cast<QWidget*>(subtitle_), static_cast<QWidget*>(url_),
                           static_cast<QWidget*>(notes_)}) {
        setInvalid(field, false);
    }
    urlTimer_->stop();
    setUrlState(QString(), {});
    if (!draft.url.empty()) {
        checkWebsite();  // an existing website shows its tick straight away
    }
    dirty_ = false;
    unsavedDot_->hide();
    updatePreview();
    updatePasswordChecks();
    updatePasswordNote();
    updateNotesCounter();
    filling_ = false;
}

void EntryEditor::setCategories(const std::vector<core::Category>& categories) {
    const bool wasFilling = filling_;
    filling_ = true;
    const QVariant chosen = category_->count() > 0 ? category_->currentData() : QVariant::fromValue<qlonglong>(kNoCategory);
    category_->clear();
    category_->addItem(icon("inbox", QColor(palette::kTextSecondary), 16), Text::tr("Uncategorized"), kNoCategory);
    for (const core::Category& category : categories) {
        category_->addItem(icon(QString::fromStdString(category.icon), QColor(palette::kTextSecondary), 16),
                           QString::fromStdString(category.name), QVariant::fromValue<qlonglong>(category.id));
    }
    category_->setCurrentIndex(std::max(0, category_->findData(chosen)));
    filling_ = wasFilling;
}

core::EntryDraft EntryEditor::draft() const {
    core::EntryDraft draft;
    draft.title = title_->text().toStdString();
    draft.subtitle = subtitle_->text().toStdString();
    draft.url = url_->text().toStdString();
    draft.username = username_->text().toStdString();
    draft.password = password_->text().toStdString();
    draft.notes = notes_->toPlainText().toStdString();
    const qlonglong category = category_->currentData().toLongLong();
    if (category != kNoCategory) {
        draft.category_id = category;
    }
    draft.tags = tags_->tags();
    draft.favorite = favorite_;
    // Saved again only when it really changed (a new credential: whenever one was typed).
    draft.password_edited = draft.password != originalPassword_;
    return draft;
}

void EntryEditor::focusTitle() {
    title_->setFocus();
    title_->selectAll();
}

void EntryEditor::focusTags() {
    scroll_->ensureWidgetVisible(tags_);
    tags_->focusInput();
}

bool EntryEditor::commitPendingTag() {
    return tags_->commitTyped();
}

void EntryEditor::showProblem(core::EntryProblem problem) {
    switch (problem) {
    case core::EntryProblem::None:
        return;
    case core::EntryProblem::NoTitle:
        setFieldMessage(titleMessage_, Text::tr("Give the credential a title."));
        setInvalid(title_, true);
        break;
    case core::EntryProblem::TitleTooLong:
        setFieldMessage(titleMessage_, QString(Text::tr("Use %1 characters or fewer.")).arg(core::kMaxTitleLength));
        break;
    case core::EntryProblem::TitleNoLetters:
        setFieldMessage(titleMessage_, Text::tr("Use at least one letter or number."));
        setInvalid(title_, true);
        break;
    case core::EntryProblem::SubtitleTooLong:
        setFieldMessage(subtitleMessage_, QString(Text::tr("Use %1 characters or fewer.")).arg(core::kMaxSubtitleLength));
        setInvalid(subtitle_, true);
        scroll_->ensureWidgetVisible(subtitle_);
        subtitle_->setFocus();
        shake(subtitle_);
        return;
    case core::EntryProblem::BadWebsite: {
        const QString hint = websiteHint(url_->text().toStdString());
        setUrlState("error", hint.isEmpty() ? QString(Text::tr("Use a full web address, e.g. github.com.")) : hint);
    }
        setInvalid(url_, true);
        scroll_->ensureWidgetVisible(url_);
        url_->setFocus();
        shake(url_);
        return;
    case core::EntryProblem::UsernameTooLong:
        checkLength(username_, usernameMessage_, core::kMaxUsernameLength);
        scroll_->ensureWidgetVisible(username_);
        username_->setFocus();
        shake(username_);
        return;
    case core::EntryProblem::WebsiteTooLong:
        setUrlState("error", QString(Text::tr("Use %1 characters or fewer.")).arg(core::kMaxWebsiteLength));
        setInvalid(url_, true);
        scroll_->ensureWidgetVisible(url_);
        url_->setFocus();
        shake(url_);
        return;
    case core::EntryProblem::PasswordTooLong:
        updatePasswordNote();
        setInvalid(password_, true);
        scroll_->ensureWidgetVisible(password_);
        password_->setFocus();
        shake(password_);
        return;
    case core::EntryProblem::NotesTooLong:
        setInvalid(notes_, true);
        updateNotesCounter();
        scroll_->ensureWidgetVisible(notes_);
        notes_->setFocus();
        shake(notes_);
        return;
    case core::EntryProblem::TooManyTags:
        setFieldMessage(tagsMessage_, QString(Text::tr("A credential can have up to %1 tags.")).arg(core::kMaxTags));
        scroll_->ensureWidgetVisible(tags_);
        shake(tags_);
        return;
    }
    scroll_->ensureWidgetVisible(title_);
    title_->setFocus();
    shake(title_);
}

void EntryEditor::clearAll() {
    filling_ = true;
    for (QLineEdit* edit : {title_, subtitle_, url_, username_, password_}) {
        edit->clear();
    }
    setPasswordVisible(false);
    passwordNote_->clear();
    if (generator_ != nullptr) {
        generator_->dismiss();  // and its password is wiped
    }
    notes_->clear();
    tags_->clearAll();
    category_->clear();
    core::wipe_secret(originalPassword_);  // the saved password, kept only to notice a change
    generated_ = false;
    favorite_ = false;
    usernameModel_->setStringList({});
    urlTimer_->stop();
    setUrlState(QString(), {});
    unsavedDot_->hide();
    for (QLabel* message : {titleMessage_, subtitleMessage_, urlMessage_, usernameMessage_, tagsMessage_}) {
        setFieldMessage(message, {});
    }
    for (QWidget* field : {static_cast<QWidget*>(title_), static_cast<QWidget*>(subtitle_), static_cast<QWidget*>(url_)}) {
        setInvalid(field, false);
    }
    dirty_ = false;
    filling_ = false;
}

void EntryEditor::markDirty() {
    if (filling_) {
        return;
    }
    if (!dirty_) {
        // The first change: the dot beside the heading fades in.
        unsavedDot_->show();
        if (motion::enabled()) {
            auto* effect = new QGraphicsOpacityEffect(unsavedDot_);
            unsavedDot_->setGraphicsEffect(effect);
            auto* fade = new QPropertyAnimation(effect, "opacity", unsavedDot_);
            fade->setDuration(motion::kFast);
            fade->setEasingCurve(motion::easing());
            fade->setStartValue(0.0);
            fade->setEndValue(1.0);
            connect(fade, &QPropertyAnimation::finished, unsavedDot_, [this] { unsavedDot_->setGraphicsEffect(nullptr); });
            fade->start(QAbstractAnimation::DeleteWhenStopped);
        }
    }
    dirty_ = true;
}

void EntryEditor::updatePreview() {
    const QString title = title_->text().trimmed();
    const QString shownTitle = title.isEmpty() ? QString(Text::tr("Untitled")) : title;
    const QString letter = monogramLetter(shownTitle);
    const QString category = category_->currentText();
    // The monogram and the category pill cross-fade when they change; the text just updates.
    if (!filling_ && isVisible() && (letter != previewLetter_ || category != previewCategory_)) {
        crossFade(previewIcon_);
        crossFade(previewChip_);
    }
    previewLetter_ = letter;
    previewCategory_ = category;
    previewIcon_->setEntry(title.isEmpty() ? QString("?") : title, url_->text());  // the site's icon if VAULT has it
    previewTitle_->setText(shownTitle);
    previewTitle_->setProperty("placeholder", title.isEmpty());
    previewTitle_->style()->unpolish(previewTitle_);
    previewTitle_->style()->polish(previewTitle_);
    const QString subtitle = subtitle_->text().trimmed();
    previewSubtitle_->setText(subtitle);
    previewSubtitle_->setVisible(!subtitle.isEmpty());
    previewChipIcon_->setPixmap(category_->itemIcon(category_->currentIndex()).pixmap(QSize(14, 14)));
    previewChipText_->setText(category.isEmpty() ? QString(Text::tr("Uncategorized")) : category);
    favoriteButton_->setIcon(QIcon(starPixmap(favorite_, favorite_ ? QColor(palette::kFavorite) : QColor(palette::kTextSecondary),
                                              20, devicePixelRatioF())));
    favoriteButton_->setToolTip(favorite_ ? Text::tr("Remove from Favorites") : Text::tr("Add to Favorites"));
}

QString EntryEditor::currentTitle() const {
    return title_->text().trimmed();
}

void EntryEditor::updatePasswordChecks() {
    std::string text = password_->text().toStdString();
    const core::PasswordBasics basics = core::password_basics(text);
    core::wipe_secret(text);

    // The strength bar, its label and the hint: a level, a finding and a fixed sentence, nothing of
    // the password. The credential's own words are tried too ("Synthflix2024" for Synthflix).
    std::string scored = password_->text().toStdString();
    const core::StrengthReport report = passwordScorer().score(
        scored, {title_->text().toStdString(), username_->text().toStdString(), url_->text().toStdString()});
    core::wipe_secret(scored);
    const core::Strength strength = report.strength;
    const QColor colour = strengthColor(strength);
    const QString hint = Text::tr(core::strength_hint(report).c_str());
    strengthBar_->setLevel(basics.length == 0 ? 0 : static_cast<int>(strength) + 1, colour, !filling_);
    if (basics.length == 0) {
        strengthLabel_->setText(Text::tr("No password yet"));
        strengthLabel_->setStyleSheet(QString("color: %1;").arg(QColor(palette::kTextMuted).name()));
    } else {
        const QString finding = hint.isEmpty() || report.findings.empty() ? QString()
                                                                          : findingLabel(report.findings.front());
        strengthLabel_->setText(finding.isEmpty() ? strengthName(strength)
                                                  : QString("%1 · %2").arg(strengthName(strength), finding));
        strengthLabel_->setStyleSheet(QString("color: %1;").arg(colour.name()));
    }
    if (hint != strengthHint_->text()) {
        if (!filling_ && strengthHint_->isVisible() && !hint.isEmpty()) {
            crossFade(strengthHint_);  // the advice fades from the old sentence to the new one
        }
        strengthHint_->setText(hint);
        strengthHint_->setVisible(!hint.isEmpty());
    }

    const bool met[] = {basics.length >= 12, basics.uppercase, basics.lowercase, basics.digits && basics.symbols};
    for (int i = 0; i < 4; ++i) {
        const int state = basics.length == 0 ? 0 : (met[i] ? 2 : 1);  // empty, not yet, met
        if (checkStates_[i] == state) {
            continue;
        }
        if (checkStates_[i] >= 0 && !filling_) {
            crossFade(checkIcons_[i]);  // the tick fades in or out
        }
        checkStates_[i] = state;
        checkIcons_[i]->setPixmap(state == 2 ? iconPixmap("circle-check", QColor(palette::kSuccess), 16)
                                             : iconPixmap("circle", QColor(palette::kTextMuted), 16));
        checkTexts_[i]->setProperty("met", state == 2);
        checkTexts_[i]->style()->unpolish(checkTexts_[i]);
        checkTexts_[i]->style()->polish(checkTexts_[i]);
    }
    updatePasswordNote();
}

void EntryEditor::updatePasswordNote() {
    // Editing a saved password: remind to change it on the website too. The comparison is done
    // here and nothing more is kept.
    bool changed = false;
    if (mode_ == Mode::Edit) {
        std::string now = password_->text().toStdString();
        changed = now != originalPassword_;
        core::wipe_secret(now);
    }
    QString note;
    bool warning = false;
    std::string typed = password_->text().toStdString();
    const std::size_t length = core::utf8_length(typed);  // characters, like the core's rule
    core::wipe_secret(typed);
    if (length > core::kMaxStoredPasswordLength) {
        note = QString(Text::tr("Use %1 characters or fewer (%2 now).")).arg(core::kMaxStoredPasswordLength).arg(length);
        warning = true;
    } else if (changed) {
        note = generated_ ? Text::tr("New password from the generator. Change it on the website too, then save.")
                          : Text::tr("You're changing this password. Update it on the website too.");
        warning = true;
    } else if (generated_) {
        note = Text::tr("New password from the generator. Save to keep it.");
    }
    passwordNote_->setText(note);
    passwordNote_->setProperty("warning", warning);
    passwordNote_->style()->unpolish(passwordNote_);
    passwordNote_->style()->polish(passwordNote_);
}

void EntryEditor::checkWebsite() {
    const std::string typed = url_->text().toStdString();
    if (core::trim(typed).empty()) {
        setUrlState(QString(), {});
        return;
    }
    const QString hint = websiteHint(typed);
    setUrlState(hint.isEmpty() ? QString() : QString("hint"), hint);  // a good address needs no message
}

void EntryEditor::setUrlState(const QString& state, const QString& message) {
    if (urlMessage_->property("state").toString() != state && !state.isEmpty() && !filling_) {
        crossFade(urlMessage_);
    }
    urlMessage_->setProperty("state", state);
    urlMessage_->style()->unpolish(urlMessage_);
    urlMessage_->style()->polish(urlMessage_);
    urlMessage_->setText(urlMessage_->fontMetrics().elidedText(message, Qt::ElideRight, std::max(80, urlMessage_->width())));
}

void EntryEditor::updateNotesCounter() {
    const std::size_t length = core::utf8_length(notes_->toPlainText().toStdString());
    const std::size_t limit = core::kMaxNotesLength;
    const bool near = length + 200 > limit;
    notesCounter_->setVisible(near);
    notesCounter_->setText(QString("%1 / %2").arg(QLocale().toString(static_cast<qulonglong>(length)),
                                                  QLocale().toString(static_cast<qulonglong>(limit))));
    const bool over = length > limit;
    notesCounter_->setProperty("over", over);
    notesCounter_->style()->unpolish(notesCounter_);
    notesCounter_->style()->polish(notesCounter_);
    if (!over) {
        setInvalid(notes_, false);
    }
}

void EntryEditor::setFieldMessage(QLabel* label, const QString& message) {
    label->setText(message);
}

void EntryEditor::setInvalid(QWidget* field, bool invalid) {
    if (field->property("invalid").toBool() == invalid) {
        return;
    }
    field->setProperty("invalid", invalid);
    field->style()->unpolish(field);
    field->style()->polish(field);
}

void EntryEditor::checkLength(QLineEdit* field, QLabel* message, std::size_t limit) {
    const std::size_t length = core::utf8_length(core::trim(field->text().toStdString()));
    const bool tooLong = length > limit;
    setInvalid(field, tooLong);
    setFieldMessage(message, tooLong ? QString(Text::tr("Use %1 characters or fewer (%2 now).")).arg(limit).arg(length) : QString());
}

void EntryEditor::setPasswordVisible(bool visible) {
    password_->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
    // Hidden, the dots get room between them so they can be counted; shown, the letters go
    // back to the normal spacing of the monospaced font.
    QFont font = password_->font();
    font.setLetterSpacing(QFont::AbsoluteSpacing, visible ? 0.0 : kMaskSpacing);
    password_->setFont(font);
    showPassword_->setIcon(icon(visible ? "eye-off" : "eye", QColor(palette::kTextSecondary), 16));
    showPassword_->setToolTip(visible ? Text::tr("Hide password") : Text::tr("Show password"));
}

void EntryEditor::shake(QWidget* widget) {
    if (!motion::enabled()) {
        return;
    }
    // A few px left and right, then back where the layout put it.
    const int baseX = widget->x();
    auto* animation = new QVariantAnimation(widget);
    animation->setDuration(motion::kEmphasis);
    animation->setStartValue(0);
    animation->setKeyValueAt(0.15, 6);
    animation->setKeyValueAt(0.35, -6);
    animation->setKeyValueAt(0.55, 4);
    animation->setKeyValueAt(0.75, -3);
    animation->setEndValue(0);
    connect(animation, &QVariantAnimation::valueChanged, widget,
            [widget, baseX](const QVariant& offset) { widget->move(baseX + offset.toInt(), widget->y()); });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void EntryEditor::keyPressEvent(QKeyEvent* event) {
    // The fields don't use Esc, so it reaches the editor from any of them.
    if (event->key() == Qt::Key_Escape) {
        emit cancelRequested(true);
        return;
    }
    QWidget::keyPressEvent(event);
}

void EntryEditor::setGeneratedPassword(const QString& password) {
    generated_ = true;
    password_->setText(password);  // updates the checks and the note
    setPasswordVisible(false);
    updatePasswordNote();
    markDirty();
}

void EntryEditor::setGeneratorDefaults(const QString& preset, int length, int words) {
    generatorPreset_ = preset;
    generatorLength_ = length;
    generatorWords_ = words;
    if (generator_ != nullptr && !generator_->isVisible()) {
        if (savedRulesSource) {
            generator_->setSavedRules(savedRulesSource());
        }
        generator_->setDefaults(preset, length, words);
    }
}

}  // namespace vault::ui
