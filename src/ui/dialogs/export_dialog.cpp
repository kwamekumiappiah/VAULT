#include "ui/dialogs/export_dialog.h"
#include "ui/text.h"

#include <QApplication>
#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/password_generator.h"  // wipe_secret
#include "ui/icons.h"
#include "ui/master_input.h"
#include "ui/palette.h"
#include "ui/widgets/toggle_switch.h"

namespace vault::ui {

namespace {

QLabel* text(const QString& words, const char* objectName, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

}  // namespace

ExportDialog::ExportDialog(ExportFn exportFn, const QString& fileName, std::size_t items, QWidget* parent)
    : VaultDialog(parent), export_(std::move(exportFn)) {
    setFixedWidth(480);
    auto* heading = text(Text::tr("Export your vault?"), "dialogTitle", this);
    auto* intro = text(Text::tr("All %n item(s) go into \"%1\", to move them to another password manager.", nullptr,
                                static_cast<int>(items))
                           .arg(fileName),
                       "subtitle", this);

    // The warning: what this file is, in plain words.
    auto* warning = new QWidget(this);
    warning->setObjectName("dangerBox");
    {
        auto* icon = new QLabel(warning);
        icon->setPixmap(iconPixmap("circle-exclamation-point", QColor(palette::kDanger), 20));
        icon->setAlignment(Qt::AlignTop);
        auto* words = text(Text::tr("This file is NOT encrypted. Anyone who opens it, or any program that can read your "
                           "files, can read every password in it.\n"
                           "Import it into the other password manager straight away, then delete it. Don't email "
                           "it, put it in a cloud folder, or open it in Excel."),
                           "dangerText", warning);
        auto* row = new QHBoxLayout(warning);
        row->setContentsMargins(12, 10, 12, 10);
        row->setSpacing(10);
        row->addWidget(icon, 0, Qt::AlignTop);
        row->addWidget(words, 1);
    }

    understand_ = new ToggleSwitch(this);
    auto* understandText = text(Text::tr("I understand anyone who opens this file can read my passwords"), "confirmLabel", this);
    auto* understandRow = new QHBoxLayout;
    understandRow->setSpacing(10);
    understandRow->addWidget(understand_, 0, Qt::AlignTop);
    understandRow->addWidget(understandText, 1);

    password_ = new QLineEdit(this);
    password_->setObjectName("passwordEdit");
    password_->setEchoMode(QLineEdit::Password);
    password_->setMaxLength(256);
    password_->setPlaceholderText(Text::tr("Your master password"));
    password_->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
    spaceOutDots(password_);

    problem_ = text(QString(), "setupNote", this);
    problem_->setProperty("warning", true);
    problem_->hide();

    // Cancel is the default, so Enter never writes the file by accident.
    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    cancel->setDefault(true);
    exportButton_ = new QPushButton(Text::tr("Export"), this);
    exportButton_->setObjectName("dangerButton");
    exportButton_->setEnabled(false);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(exportButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addWidget(warning);
    layout->addSpacing(2);
    layout->addLayout(understandRow);
    layout->addSpacing(4);
    layout->addWidget(text(Text::tr("Confirm with your master password:"), "hint", this));
    layout->addWidget(password_);
    layout->addWidget(problem_);
    layout->addSpacing(8);
    layout->addLayout(buttons);
    layout->addStretch(1);

    connect(password_, &QLineEdit::textChanged, this, &ExportDialog::update);
    connect(understand_, &ToggleSwitch::toggled, this, &ExportDialog::update);
    connect(exportButton_, &QPushButton::clicked, this, &ExportDialog::submit);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    password_->setFocus();
}

ExportDialog::~ExportDialog() {
    QString typed = password_->text();
    typed.fill(QChar(u'\0'));
    password_->clear();
}

void ExportDialog::update() {
    exportButton_->setEnabled(understand_->isChecked() && !password_->text().isEmpty());
}

void ExportDialog::submit() {
    if (!exportButton_->isEnabled()) {
        return;
    }
    std::string master = takeMasterPassword(password_);
    problem_->hide();
    exportButton_->setText(Text::tr("Exporting…"));
    exportButton_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    repaint();  // checking the master password takes a moment (Argon2id)
    const core::session::Status status = export_(master, exported_);
    QApplication::restoreOverrideCursor();
    core::wipe_secret(master);
    exportButton_->setText(Text::tr("Export"));
    if (status.ok()) {
        accept();
        return;
    }
    if (status.code() == core::session::ErrorCode::WrongPasswordOrDamaged) {
        problem_->setText(Text::tr("That's not your master password. Nothing was written."));
        shakeWidget(password_);
        password_->setFocus();
    } else {
        problem_->setText(QString(Text::tr("The file wasn't written (%1).")).arg(errorText(status)));
    }
    problem_->show();
    layout()->activate();
    adjustSize();
    update();
}

}  // namespace vault::ui
