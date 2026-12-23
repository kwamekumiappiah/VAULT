#include "ui/dialogs/backups_dialog.h"
#include "ui/text.h"

#include <algorithm>

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "core/vault_stats.h"
#include "ui/dialogs/confirm_dialog.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kListMaxHeight = 300;  // more backups than fit scroll

QLabel* text(const QString& words, const char* objectName, QWidget* parent, bool wrap = true) {
    auto* label = new QLabel(words, parent);
    label->setObjectName(objectName);
    label->setWordWrap(wrap);
    return label;
}

QLabel* iconLabel(const char* name, const char* colour, QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setPixmap(iconPixmap(name, QColor(colour), 20));
    label->setFixedSize(24, 24);
    label->setAlignment(Qt::AlignCenter);
    return label;
}

QToolButton* iconButton(const char* name, const QString& tip, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setObjectName("fieldButton");
    button->setIcon(icon(name, QColor(palette::kTextSecondary), 16));
    button->setToolTip(tip);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QPushButton* smallPrimary(const QString& words, QWidget* parent) {
    auto* button = new QPushButton(words, parent);
    button->setObjectName("primaryButton");
    button->setProperty("small", true);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

// "23 Dec 2026, 14:05 (3 days ago)"
QString when(const QDateTime& time) {
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    return QString("%1 (%2)").arg(QLocale().toString(time, Text::tr("d MMM yyyy, HH:mm")),
                                  timeAgo(time.toSecsSinceEpoch(), now));
}

QFrame* rowFrame(QWidget* parent) {
    auto* frame = new QFrame(parent);
    frame->setObjectName("backupRow");
    return frame;
}

}  // namespace

BackupsDialog::BackupsDialog(const std::vector<core::BackupRecord>& backups, const QString& safetyCopy,
                             ForgetFn forget, DiscardFn discard, QWidget* parent)
    : VaultDialog(parent), forget_(std::move(forget)), discard_(std::move(discard)), safetyCopy_(safetyCopy) {
    setFixedWidth(540);

    auto* heading = text(Text::tr("Backups"), "dialogTitle", this);
    auto* intro = text(Text::tr("Restore a backup, or undo your last restore. Restoring always asks for the passwords first."),
                       "subtitle", this);

    // 1. Before your last restore
    auto* safetyHeading = text(Text::tr("Before your last restore"), "backupSection", this);
    safetyPart_ = new QWidget(this);
    buildSafetyPart();

    // 2. Your backups
    auto* listHeading = text(Text::tr("Your backups"), "backupSection", this);
    auto* listArea = new QScrollArea(this);
    listArea->setObjectName("backupList");
    listArea->setFrameShape(QFrame::NoFrame);
    listArea->setWidgetResizable(true);
    listArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* list = new QWidget(listArea);
    list->setObjectName("backupListContent");
    listLayout_ = new QVBoxLayout(list);
    listLayout_->setContentsMargins(0, 0, 4, 0);
    listLayout_->setSpacing(8);
    emptyList_ = text(Text::tr("No backups made yet. Use Backup Vault in Settings to make one; it is listed here."),
                      "dataRowHint", list);
    emptyList_->hide();
    listLayout_->addWidget(emptyList_);
    for (const core::BackupRecord& backup : backups) {
        listLayout_->addWidget(backupRow(backup));
        ++rows_;
    }
    listLayout_->addStretch(1);
    listArea->setWidget(list);
    if (rows_ == 0) {
        showEmptyList();
    }
    listArea->setFixedHeight(std::min(kListMaxHeight, list->sizeHint().height()));

    problem_ = text(QString(), "setupNote", this);
    problem_->setProperty("warning", true);
    problem_->hide();

    // 3. Another file, and Close
    auto* another = new QPushButton(Text::tr("Restore from another file..."), this);
    another->setObjectName("securityLink");
    another->setCursor(Qt::PointingHandCursor);
    another->setToolTip(Text::tr("Pick a backup that isn't listed, e.g. one made on another PC."));
    auto* close = new QPushButton(Text::tr("Close"), this);
    close->setDefault(true);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(another, 0, Qt::AlignVCenter);
    buttons->addStretch(1);
    buttons->addWidget(close);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(8);
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addSpacing(8);
    layout->addWidget(safetyHeading);
    layout->addWidget(safetyPart_);
    layout->addSpacing(8);
    layout->addWidget(listHeading);
    layout->addWidget(listArea);
    layout->addWidget(problem_);
    layout->addSpacing(10);
    layout->addLayout(buttons);

    connect(another, &QPushButton::clicked, this, [this] { choose(Action::PickFile); });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    close->setFocus();
}

void BackupsDialog::choose(Action action, const QString& path) {
    choice_.action = action;
    choice_.path = path;
    accept();
}

void BackupsDialog::buildSafetyPart() {
    auto* partLayout = new QVBoxLayout(safetyPart_);
    partLayout->setContentsMargins(0, 0, 0, 0);

    // Nothing to undo (also what is left after Delete).
    auto* none = rowFrame(safetyPart_);
    {
        auto* row = new QHBoxLayout(none);
        row->setContentsMargins(12, 10, 12, 10);
        row->setSpacing(10);
        row->addWidget(iconLabel("info", palette::kTextMuted, none), 0, Qt::AlignTop);
        row->addWidget(text(Text::tr("Nothing to undo. When you restore a backup, the vault it replaces is kept here, so you "
                            "can switch back."),
                            "dataRowHint", none),
                       1);
    }
    partLayout->addWidget(none);

    const QFileInfo info(safetyCopy_);
    if (safetyCopy_.isEmpty() || !info.exists()) {
        return;
    }
    none->hide();
    auto* copy = rowFrame(safetyPart_);
    {
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(text(Text::tr("Your vault from before the restore"), "dataRowTitle", copy));
        words->addWidget(text(QString(Text::tr("Last changed %1")).arg(when(info.lastModified())), "dataRowHint", copy));
        auto* switchBack = smallPrimary(Text::tr("Switch back"), copy);
        switchBack->setToolTip(Text::tr("Puts this vault back. The one you have now becomes the safety copy, so you can "
                               "switch again."));
        auto* remove = iconButton("trash", Text::tr("Delete the safety copy"), copy);
        auto* row = new QHBoxLayout(copy);
        row->setContentsMargins(12, 10, 10, 10);
        row->setSpacing(10);
        row->addWidget(iconLabel("archive", palette::kColorSky, copy), 0, Qt::AlignTop);
        row->addLayout(words, 1);
        row->addWidget(switchBack, 0, Qt::AlignVCenter);
        row->addWidget(remove, 0, Qt::AlignVCenter);
        connect(switchBack, &QPushButton::clicked, this, [this] { choose(Action::SwitchBack, safetyCopy_); });
        connect(remove, &QToolButton::clicked, this, [this, copy, none] {
            ConfirmDialog confirm(Text::tr("Delete the safety copy?"),
                                  Text::tr("You can't switch back to the vault from before the restore after this. Your "
                                  "current vault and your backups stay as they are."),
                                  Text::tr("Delete"), this);
            if (confirm.exec() != QDialog::Accepted) {
                return;
            }
            if (!discard_()) {
                problem_->setText(Text::tr("VAULT couldn't delete the safety copy. It may be open in another program."));
                problem_->show();
                return;
            }
            crossFade(safetyPart_);  // the row fades to "Nothing to undo"
            copy->hide();
            none->show();
        });
    }
    partLayout->addWidget(copy);
}

QWidget* BackupsDialog::backupRow(const core::BackupRecord& backup) {
    const QString path = QString::fromStdString(backup.path);  // stored as UTF-8
    const QFileInfo info(path);
    const bool found = info.exists() && info.isFile();
    auto* frame = rowFrame(nullptr);

    auto* words = new QVBoxLayout;
    words->setSpacing(2);
    auto* name = text(info.fileName(), "dataRowTitle", frame, false);
    name->setToolTip(QDir::toNativeSeparators(path));
    words->addWidget(name);
    words->addWidget(text(QString(Text::tr("Made %1\nin %2"))
                              .arg(when(QDateTime::fromSecsSinceEpoch(backup.at)),
                                   QDir::toNativeSeparators(info.absolutePath())),
                          "dataRowHint", frame));
    if (!found) {
        words->addWidget(text(Text::tr("Not found: plug in the drive it's on, or pick it with \"Restore from another file\"."),
                              "backupMissing", frame));
    }

    auto* restore = smallPrimary(Text::tr("Restore"), frame);
    restore->setEnabled(found);
    restore->setToolTip(found ? QString(Text::tr("Replace your vault with this backup. It asks for the passwords first."))
                              : QString(Text::tr("The file isn't there.")));
    auto* show = iconButton("folder", Text::tr("Show in folder"), frame);
    show->setEnabled(found);
    auto* forget = iconButton("x", Text::tr("Take it off this list (the file stays)"), frame);

    auto* row = new QHBoxLayout(frame);
    row->setContentsMargins(12, 10, 10, 10);
    row->setSpacing(10);
    row->addWidget(iconLabel(found ? "hard-drive" : "circle-exclamation-point",
                             found ? palette::kColorSky : palette::kWarning, frame),
                   0, Qt::AlignTop);
    row->addLayout(words, 1);
    row->addWidget(restore, 0, Qt::AlignVCenter);
    row->addWidget(show, 0, Qt::AlignVCenter);
    row->addWidget(forget, 0, Qt::AlignVCenter);

    connect(restore, &QPushButton::clicked, this, [this, path] { choose(Action::Restore, path); });
    connect(show, &QToolButton::clicked, this, [path] {
        // Opens File Explorer with the file selected.
        QProcess::startDetached("explorer.exe", {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
    });
    const std::string stored = backup.path;
    connect(forget, &QToolButton::clicked, this, [this, frame, stored] { forgetRow(frame, stored); });
    return frame;
}

void BackupsDialog::forgetRow(QWidget* row, const std::string& storedPath) {
    if (!forget_(storedPath)) {
        problem_->setText(Text::tr("VAULT couldn't save the change. Try again."));
        problem_->show();
        return;
    }
    row->setEnabled(false);  // no second click while it fades
    const auto removeRow = [this, row] {
        row->hide();
        row->deleteLater();
        if (--rows_ == 0) {
            showEmptyList();
        }
        // The list (and the dialog) get shorter.
        if (auto* area = findChild<QScrollArea*>("backupList")) {
            QTimer::singleShot(0, this, [this, area] {
                area->setFixedHeight(std::min(kListMaxHeight, area->widget()->sizeHint().height()));
                adjustSize();
            });
        }
    };
    if (!motion::enabled()) {
        removeRow();
        return;
    }
    auto* fade = new QGraphicsOpacityEffect(row);
    row->setGraphicsEffect(fade);
    auto* animation = new QPropertyAnimation(fade, "opacity", row);
    animation->setDuration(motion::kFast);
    animation->setEasingCurve(motion::easing());
    animation->setStartValue(1.0);
    animation->setEndValue(0.0);
    connect(animation, &QPropertyAnimation::finished, this, removeRow);
    animation->start();
}

void BackupsDialog::showEmptyList() { emptyList_->show(); }

}  // namespace vault::ui
