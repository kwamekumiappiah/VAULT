#include "ui/widgets/entry_editor.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>

#include "core/text_rules.h"
#include "ui/icons.h"
#include "ui/widgets/generator_popover.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/widgets/tag_input.h"

namespace vault::ui {

namespace {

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

QLineEdit* makeLine(const QString& placeholder, QWidget* parent) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName("editorField");
    edit->setPlaceholderText(placeholder);
    edit->setFixedHeight(kFieldHeight);
    return edit;
}

}  // namespace

EntryEditor::EntryEditor(QWidget* parent) : QWidget(parent) {
    // --- Header ---
    auto* header = new QFrame(this);
    header->setObjectName("detailHeader");
    heading_ = new QLabel(header);
    heading_->setObjectName("detailTitle");
    heading_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* note = new QLabel("Demo vault: changes are kept until VAULT closes; saving to disk arrives in M14.", header);
    note->setObjectName("detailSubtitle");
    note->setWordWrap(true);
    auto* headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(18, 14, 18, 14);
    headerLayout->setSpacing(4);
    headerLayout->addWidget(heading_);
    headerLayout->addWidget(note);

    // --- The form ---
    auto* form = new QWidget(this);
    form->setObjectName("editorForm");

    title_ = makeLine("e.g. GitHub", form);
    title_->setMaxLength(static_cast<int>(core::kMaxTitleLength) + 16);  // room to see "too long"
    titleMessage_ = makeMessage(form);
    subtitle_ = makeLine("Optional, e.g. Code hosting", form);
    subtitle_->setMaxLength(static_cast<int>(core::kMaxSubtitleLength) + 16);
    subtitleMessage_ = makeMessage(form);
    url_ = makeLine("e.g. github.com", form);
    urlMessage_ = makeMessage(form);
    username_ = makeLine("Optional", form);

    password_ = makeLine("Optional", form);
    password_->setObjectName("passwordEdit");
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
    generate->setToolTip("Generate a password");
    generate->setCursor(Qt::PointingHandCursor);
    generate->setFocusPolicy(Qt::NoFocus);
    connect(generate, &QToolButton::clicked, this, [this] {
        if (generator_ == nullptr) {
            generator_ = new GeneratorPopover(window());
            connect(generator_, &GeneratorPopover::used, this, &EntryEditor::setGeneratedPassword);
        }
        generator_->open(password_, generateButton_);
    });
    auto* passwordRow = new QHBoxLayout;
    passwordRow->setSpacing(6);
    passwordRow->addWidget(password_, 1);
    passwordRow->addWidget(showPassword_);
    passwordRow->addWidget(generate);
    setPasswordVisible(false);

    category_ = new QComboBox(form);
    category_->setObjectName("editorCombo");
    category_->setFixedHeight(kFieldHeight);
    category_->setIconSize(QSize(16, 16));

    tags_ = new TagInput(form);
    tagsMessage_ = makeMessage(form);

    notes_ = new QPlainTextEdit(form);
    notes_->setObjectName("editorNotes");
    notes_->setPlaceholderText("Optional");
    notes_->setFixedHeight(110);
    notes_->setTabChangesFocus(true);

    auto* formLayout = new QVBoxLayout(form);
    formLayout->setContentsMargins(18, 6, 18, 160);  // room below for the tag suggestions
    formLayout->setSpacing(6);
    formLayout->addWidget(makeCaption("Title", form));
    formLayout->addWidget(title_);
    formLayout->addWidget(titleMessage_);
    formLayout->addWidget(makeCaption("Description", form));
    formLayout->addWidget(subtitle_);
    formLayout->addWidget(subtitleMessage_);
    formLayout->addWidget(makeCaption("Website", form));
    formLayout->addWidget(url_);
    formLayout->addWidget(urlMessage_);
    formLayout->addWidget(makeCaption("Username", form));
    formLayout->addWidget(username_);
    formLayout->addSpacing(kMessageHeight);
    formLayout->addWidget(makeCaption("Password", form));
    formLayout->addLayout(passwordRow);
    passwordNote_ = new QLabel(form);
    passwordNote_->setObjectName("fieldNote");
    passwordNote_->setFixedHeight(kMessageHeight);
    formLayout->addWidget(passwordNote_);
    formLayout->addWidget(makeCaption("Category", form));
    formLayout->addWidget(category_);
    formLayout->addSpacing(kMessageHeight);
    formLayout->addWidget(makeCaption("Tags", form));
    formLayout->addWidget(tags_);
    formLayout->addWidget(tagsMessage_);
    formLayout->addWidget(makeCaption("Notes", form));
    formLayout->addWidget(notes_);
    formLayout->addStretch();

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("detailScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setWidget(form);
    roundScrollCorners(scroll_, QMargins(18, 0, 18, 0), 10);  // the fields' corners, 18 px in

    // --- Footer ---
    auto* cancel = new QPushButton("Cancel", this);
    cancel->setAutoDefault(false);
    cancel->setToolTip("Leave without saving (Esc)");
    saveButton_ = new QPushButton("Save", this);
    saveButton_->setObjectName("primaryButton");
    saveButton_->setAutoDefault(false);
    saveButton_->setToolTip("Save (Ctrl+S)");
    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(18, 10, 18, 16);
    footer->addStretch();
    footer->addWidget(cancel);
    footer->addWidget(saveButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 0);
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
    connect(subtitle_, &QLineEdit::textEdited, this,
            [this] { checkLength(subtitle_, subtitleMessage_, core::kMaxSubtitleLength); });
    connect(url_, &QLineEdit::textEdited, this, [this] {
        setFieldMessage(urlMessage_, {});
        setInvalid(url_, false);
    });
    connect(category_, qOverload<int>(&QComboBox::activated), this, &EntryEditor::markDirty);
    connect(notes_, &QPlainTextEdit::textChanged, this, &EntryEditor::markDirty);
    connect(password_, &QLineEdit::textEdited, passwordNote_, &QLabel::clear);  // typed over: no longer generated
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
                        const std::vector<core::Category>& categories, const std::vector<std::string>& knownTags) {
    filling_ = true;
    mode_ = mode;
    heading_->setText(heading);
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

    for (QLabel* message : {titleMessage_, subtitleMessage_, urlMessage_, tagsMessage_}) {
        setFieldMessage(message, {});
    }
    for (QWidget* field : {static_cast<QWidget*>(title_), static_cast<QWidget*>(subtitle_), static_cast<QWidget*>(url_)}) {
        setInvalid(field, false);
    }
    dirty_ = false;
    filling_ = false;
}

void EntryEditor::setCategories(const std::vector<core::Category>& categories) {
    const bool wasFilling = filling_;
    filling_ = true;
    const QVariant chosen = category_->count() > 0 ? category_->currentData() : QVariant::fromValue<qlonglong>(kNoCategory);
    category_->clear();
    category_->addItem(icon("inbox", QColor(palette::kTextSecondary), 16), "Uncategorized", kNoCategory);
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
        setFieldMessage(titleMessage_, "Give the credential a title.");
        setInvalid(title_, true);
        break;
    case core::EntryProblem::TitleTooLong:
        setFieldMessage(titleMessage_, QString("Use %1 characters or fewer.").arg(core::kMaxTitleLength));
        break;
    case core::EntryProblem::TitleNoLetters:
        setFieldMessage(titleMessage_, "Use at least one letter or number.");
        setInvalid(title_, true);
        break;
    case core::EntryProblem::SubtitleTooLong:
        setFieldMessage(subtitleMessage_, QString("Use %1 characters or fewer.").arg(core::kMaxSubtitleLength));
        setInvalid(subtitle_, true);
        scroll_->ensureWidgetVisible(subtitle_);
        subtitle_->setFocus();
        shake(subtitle_);
        return;
    case core::EntryProblem::BadWebsite:
        setFieldMessage(urlMessage_, "Use a full web address, e.g. github.com or https://github.com.");
        setInvalid(url_, true);
        scroll_->ensureWidgetVisible(url_);
        url_->setFocus();
        shake(url_);
        return;
    case core::EntryProblem::TooManyTags:
        setFieldMessage(tagsMessage_, QString("A credential can have up to %1 tags.").arg(core::kMaxTags));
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
    for (QLabel* message : {titleMessage_, subtitleMessage_, urlMessage_, tagsMessage_}) {
        setFieldMessage(message, {});
    }
    for (QWidget* field : {static_cast<QWidget*>(title_), static_cast<QWidget*>(subtitle_), static_cast<QWidget*>(url_)}) {
        setInvalid(field, false);
    }
    dirty_ = false;
    filling_ = false;
}

void EntryEditor::markDirty() {
    if (!filling_) {
        dirty_ = true;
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
    setFieldMessage(message, tooLong ? QString("Use %1 characters or fewer (%2 now).").arg(limit).arg(length) : QString());
}

void EntryEditor::setPasswordVisible(bool visible) {
    password_->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
    // Hidden, the dots get room between them so they can be counted; shown, the letters go
    // back to the normal spacing of the monospaced font.
    QFont font = password_->font();
    font.setLetterSpacing(QFont::AbsoluteSpacing, visible ? 0.0 : kMaskSpacing);
    password_->setFont(font);
    showPassword_->setIcon(icon(visible ? "eye-off" : "eye", QColor(palette::kTextSecondary), 16));
    showPassword_->setToolTip(visible ? "Hide password" : "Show password");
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
    password_->setText(password);
    setPasswordVisible(false);
    passwordNote_->setText("New password from the generator. Save to keep it.");
    markDirty();
}

}  // namespace vault::ui
