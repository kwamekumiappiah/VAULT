#include "ui/dialogs/import_dialog.h"
#include "ui/text.h"

#include <set>
#include <string>

#include <QColor>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/text_rules.h"
#include "core/url.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/widgets/toggle_switch.h"

namespace vault::ui {

namespace {

constexpr std::size_t kPreviewItems = 5;
constexpr std::size_t kProblemsShown = 4;

QLabel* text(const QString& words, const char* objectName, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

// One summary line: an icon and its text.
QWidget* summaryLine(const char* iconName, const char* colour, QLabel* words, QWidget* parent) {
    auto* line = new QWidget(parent);
    auto* icon = new QLabel(line);
    icon->setPixmap(iconPixmap(iconName, QColor(colour), 16));
    icon->setFixedSize(20, 20);
    icon->setAlignment(Qt::AlignCenter);
    words->setParent(line);
    auto* row = new QHBoxLayout(line);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    row->addWidget(icon, 0, Qt::AlignTop);
    row->addWidget(words, 1);
    return line;
}



}  // namespace

ImportDialog::ImportDialog(const core::transfer::ImportFile& file, const std::vector<core::Category>& categories,
                           const QString& fileName, QWidget* parent)
    : VaultDialog(parent) {
    setFixedWidth(520);
    for (const core::transfer::ImportedItem& item : file.items) {
        (item.duplicate ? duplicates_ : fresh_) += 1;
    }
    const bool generic = file.source == core::transfer::Source::Generic;
    auto* heading = text(generic ? QString(Text::tr("Import from a CSV file"))
                                 : QString(Text::tr("Import from %1")).arg(core::transfer::source_name(file.source)),
                         "dialogTitle", this);
    auto* intro = text(Text::tr("%1: %n item(s) found. Nothing is saved until you click Import.", nullptr,
                                static_cast<int>(file.items.size()))
                           .arg(fileName),
                       "subtitle", this);

    auto* summary = new QWidget(this);
    auto* summaryLayout = new QVBoxLayout(summary);
    summaryLayout->setContentsMargins(0, 0, 0, 0);
    summaryLayout->setSpacing(8);

    addLine_ = text(QString(), "dataRowHint", summary);
    summaryLayout->addWidget(summaryLine("circle-check", palette::kSuccess, addLine_, summary));

    if (duplicates_ > 0) {
        auto* words = text(Text::tr("%n already in your vault (same website and username): skipped.", nullptr,
                                    static_cast<int>(duplicates_)),
                           "dataRowHint", summary);
        summaryLayout->addWidget(summaryLine("files", palette::kWarning, words, summary));
        anyway_ = new ToggleSwitch(summary);
        auto* anywayText = text(Text::tr("Import them anyway (you'll have two of each)"), "confirmLabel", summary);
        auto* anywayRow = new QHBoxLayout;
        anywayRow->setContentsMargins(28, 0, 0, 0);
        anywayRow->setSpacing(10);
        anywayRow->addWidget(anyway_, 0, Qt::AlignTop);
        anywayRow->addWidget(anywayText, 1);
        summaryLayout->addLayout(anywayRow);
        connect(anyway_, &ToggleSwitch::toggled, this, &ImportDialog::update);
    }

    // Folders -> categories (an existing category of the same name is used).
    std::set<std::string> existing;
    for (const core::Category& category : categories) {
        existing.insert(core::ascii_lower(category.name));
    }
    QStringList folders;
    std::set<std::string> seen;
    std::size_t made = 0;
    for (const core::transfer::ImportedItem& item : file.items) {
        if (!item.folder.empty() && seen.insert(core::ascii_lower(item.folder)).second) {
            folders << QString::fromStdString(item.folder);
            made += existing.count(core::ascii_lower(item.folder)) == 0 ? 1 : 0;
        }
    }
    if (!folders.isEmpty()) {
        const QString names = folders.size() <= 4 ? folders.join(", ")
                                                  : folders.mid(0, 4).join(", ") + QString(Text::tr(" and %1 more")).arg(folders.size() - 4);
        auto* words = text(QString(Text::tr("Folders become categories: %1%2."))
                               .arg(names, made == 0 ? QString(Text::tr(" (all exist already)"))
                                                     : QString(Text::tr(" (%1 new)")).arg(made)),
                           "dataRowHint", summary);
        summaryLayout->addWidget(summaryLine("folder", palette::kColorSky, words, summary));
    }
    if (!file.problems.empty()) {
        QString lines = Text::tr("%n row(s) can't be imported:", nullptr, static_cast<int>(file.problems.size()));
        for (std::size_t i = 0; i < file.problems.size() && i < kProblemsShown; ++i) {
            lines += QString(Text::tr("\nLine %1: %2")).arg(file.problems[i].line).arg(Text::tr(file.problems[i].reason.c_str()));
        }
        if (file.problems.size() > kProblemsShown) {
            lines += QString(Text::tr("\n...and %1 more.")).arg(file.problems.size() - kProblemsShown);
        }
        summaryLayout->addWidget(
            summaryLine("circle-exclamation-point", palette::kWarning, text(lines, "dataRowHint", summary), summary));
    }
    if (file.not_logins > 0) {
        auto* words = text(Text::tr("%n card(s) or identities skipped: VAULT stores logins and notes only.", nullptr,
                                    static_cast<int>(file.not_logins)),
                           "dataRowHint", summary);
        summaryLayout->addWidget(summaryLine("info", palette::kTextMuted, words, summary));
    }

    // The first few items: what will be added (never a password).
    preview_ = new QWidget(this);
    auto* previewLayout = new QVBoxLayout(preview_);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->setSpacing(6);
    previewLayout->addWidget(text(Text::tr("First items"), "backupSection", preview_));
    std::size_t shown = 0;
    for (const core::transfer::ImportedItem& item : file.items) {
        if (shown == kPreviewItems) {
            break;
        }
        ++shown;
        auto* frame = new QFrame(preview_);
        frame->setObjectName("backupRow");
        auto* title = text(QString::fromStdString(item.details.title), "dataRowTitle", frame);
        title->setWordWrap(false);
        QStringList about;
        if (!item.details.username.empty()) {
            about << QString::fromStdString(item.details.username);
        }
        if (const std::string domain = core::display_domain(item.details.url); !domain.empty()) {
            about << QString::fromStdString(domain);
        }
        if (!item.details.has_password) {
            about << Text::tr("no password");
        }
        auto* words = new QVBoxLayout;
        words->setSpacing(1);
        words->addWidget(title);
        words->addWidget(text(about.join(QString::fromUtf8(" · ")), "dataRowHint", frame));
        auto* row = new QHBoxLayout(frame);
        row->setContentsMargins(12, 8, 12, 8);
        row->setSpacing(10);
        row->addLayout(words, 1);
        if (item.duplicate) {
            row->addWidget(text(Text::tr("Already in your vault"), "backupMissing", frame), 0, Qt::AlignVCenter);
        }
        if (!item.folder.empty()) {
            auto* folder = text(QString::fromStdString(item.folder), "confirmLabel", frame);
            folder->setWordWrap(false);
            row->addWidget(folder, 0, Qt::AlignVCenter);
        }
        previewLayout->addWidget(frame);
    }
    if (file.items.size() > shown) {
        previewLayout->addWidget(text(QString(Text::tr("...and %1 more.")).arg(file.items.size() - shown), "dataRowHint", preview_));
    }
    preview_->setVisible(shown > 0);

    auto* note = text(Text::tr("Each password is encrypted as it is added. Afterwards VAULT offers to delete the CSV file, "
                      "which holds your passwords unencrypted."),
                      "hint", this);

    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    cancel->setDefault(true);
    importButton_ = new QPushButton(this);
    importButton_->setObjectName("primaryButton");
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(importButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addSpacing(4);
    layout->addWidget(summary);
    layout->addSpacing(4);
    layout->addWidget(preview_);
    layout->addWidget(note);
    layout->addSpacing(8);
    layout->addLayout(buttons);
    layout->addStretch(1);

    connect(importButton_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update();
    cancel->setFocus();
}

bool ImportDialog::includeDuplicates() const { return anyway_ != nullptr && anyway_->isChecked(); }

void ImportDialog::update() {
    const std::size_t adding = fresh_ + (includeDuplicates() ? duplicates_ : 0);
    addLine_->setText(adding == 0 ? QString(Text::tr("Nothing new to add."))
                                  : Text::tr("%n item(s) will be added to your vault.", nullptr, static_cast<int>(adding)));
    importButton_->setText(adding == 0 ? QString(Text::tr("Import")) : Text::tr("Import %n item(s)", nullptr, static_cast<int>(adding)));
    importButton_->setEnabled(adding > 0);
}

void ImportDialog::showEvent(QShowEvent* event) {
    VaultDialog::showEvent(event);
    if (faded_ || !motion::enabled() || !preview_->isVisible()) {
        return;
    }
    faded_ = true;
    // The first items fade in once the file has been read.
    auto* fade = new QGraphicsOpacityEffect(preview_);
    fade->setOpacity(0.0);
    preview_->setGraphicsEffect(fade);
    auto* animation = new QPropertyAnimation(fade, "opacity", preview_);
    animation->setDuration(motion::kFast);
    animation->setEasingCurve(motion::easing());
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    connect(animation, &QPropertyAnimation::finished, preview_, [this] { preview_->setGraphicsEffect(nullptr); });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

}  // namespace vault::ui
