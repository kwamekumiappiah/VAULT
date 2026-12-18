#include "ui/screens/security_page.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

#include <unordered_map>

#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/widgets/elided_label.h"
#include "ui/widgets/overlay_scroll_bar.h"

namespace vault::ui {

namespace {

// "3 months", "2 years": how long ago, in plain words.
QString ageText(std::int64_t seconds) {
    const std::int64_t days = seconds / 86400;
    if (days >= 730) {
        return QString("%1 years").arg(days / 365);
    }
    if (days >= 365) {
        return QString("over a year");
    }
    return QString("%1 months").arg(std::max<std::int64_t>(1, days / 30));
}

}  // namespace

SecurityPage::SecurityPage(QWidget* parent) : QWidget(parent) {
    auto* card = new QFrame(this);
    card->setObjectName("card");
    makeGlass(card);

    scroll_ = new QScrollArea(card);
    scroll_->setObjectName("detailScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    body_ = new QWidget;
    body_->setObjectName("detailScrollBody");
    scroll_->setWidget(body_);
    new OverlayScrollBar(scroll_, card);

    auto* title = new QLabel("Password security", body_);
    title->setObjectName("cardTitle");
    summary_ = new QLabel(body_);
    summary_->setObjectName("welcomeText");
    summary_->setWordWrap(true);
    auto* privacy = new QLabel("VAULT checks your passwords on this PC only, one at a time; nothing is sent anywhere, "
                               "and no password is kept after it is checked.",
                               body_);
    privacy->setObjectName("hint");
    privacy->setWordWrap(true);

    auto* sectionsHost = new QWidget(body_);
    sections_ = new QVBoxLayout(sectionsHost);
    sections_->setContentsMargins(0, 0, 0, 0);
    sections_->setSpacing(16);

    auto* layout = new QVBoxLayout(body_);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(8);
    layout->addWidget(title);
    layout->addWidget(summary_);
    layout->addWidget(privacy);
    layout->addSpacing(12);
    layout->addWidget(sectionsHost);
    layout->addStretch(1);

    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->addWidget(scroll_);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(card);
}

QWidget* SecurityPage::addSection(SecuritySection section, const QString& iconName, const QString& title,
                                  const QString& why, int count) {
    auto* box = new QFrame(body_);
    box->setObjectName("welcomeSection");
    auto* icon = new QLabel(box);
    icon->setPixmap(iconPixmap(iconName, QColor(count > 0 ? palette::kWarning : palette::kSuccess), 20));
    auto* heading = new QLabel(QString("%1  ·  %2").arg(title).arg(count), box);
    heading->setObjectName("welcomeTitle");
    auto* whyLabel = new QLabel(count > 0 ? why : QString("Nothing here. Well done."), box);
    whyLabel->setObjectName("hint");
    whyLabel->setWordWrap(true);
    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    head->addWidget(icon);
    head->addWidget(heading, 1);
    auto* layout = new QVBoxLayout(box);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(6);
    layout->addLayout(head);
    layout->addWidget(whyLabel);
    sections_->addWidget(box);
    anchors_.emplace_back(section, box);
    return box;
}

QWidget* SecurityPage::addRow(QVBoxLayout* into, const core::Entry& entry, const QString& detail, bool addPassword) {
    auto* row = new QFrame;
    row->setObjectName("securityRow");
    auto* title = new ElidedLabel(QString::fromStdString(entry.title), row);
    title->setObjectName("welcomeRowTitle");
    auto* detailLabel = new ElidedLabel(detail, row);
    detailLabel->setObjectName("welcomeRowDetail");
    auto* words = new QVBoxLayout;
    words->setSpacing(1);
    words->addWidget(title);
    words->addWidget(detailLabel);
    auto* open = new QPushButton("Open", row);
    open->setObjectName("smallButton");
    open->setCursor(Qt::PointingHandCursor);
    open->setToolTip("Show it in the vault");
    auto* change = new QPushButton(addPassword ? "Add password" : "Change password", row);
    change->setObjectName("smallButton");
    change->setProperty("accent", true);
    change->setCursor(Qt::PointingHandCursor);
    auto* line = new QHBoxLayout(row);
    line->setContentsMargins(10, 6, 6, 6);
    line->setSpacing(8);
    line->addLayout(words, 1);
    line->addWidget(open);
    line->addWidget(change);
    const qlonglong id = entry.id;
    connect(open, &QPushButton::clicked, this, [this, id] { emit openRequested(id); });
    connect(change, &QPushButton::clicked, this, [this, id] { emit changeRequested(id); });
    into->addWidget(row);
    return row;
}

void SecurityPage::setData(const std::vector<core::Entry>& entries, const core::AuditReport& report, bool checking,
                           std::int64_t now) {
    const int keep = scroll_->verticalScrollBar()->value();
    clear();
    std::unordered_map<std::int64_t, const core::Entry*> byId;
    for (const core::Entry& entry : entries) {
        byId[entry.id] = &entry;
    }
    auto detailOf = [](const core::Entry& entry) {
        QStringList parts;
        if (!entry.username.empty()) {
            parts << QString::fromStdString(entry.username);
        }
        if (!entry.url.empty()) {
            parts << QString::fromStdString(entry.url);
        }
        return parts.isEmpty() ? QString("No username or website") : parts.join(QString::fromUtf8("  ·  "));
    };

    const int issues = report.issues();
    summary_->setText(checking ? QString::fromUtf8("Checking your passwords… %1 of %2 done.")
                                     .arg(report.checked).arg(report.with_password)
                      : issues == 0 ? QString("Every credential looks fine.")
                                    : QString("%1 %2 could be safer. Start at the top: weak and reused passwords matter most.")
                                          .arg(issues).arg(issues == 1 ? "credential" : "credentials"));

    // Weak
    {
        QWidget* box = addSection(SecuritySection::Weak, "shield-exclamation-point", "Weak passwords",
                                  "Easy to guess: short, common, or made of words and patterns attackers try first.",
                                  static_cast<int>(report.weak.size()));
        auto* layout = static_cast<QVBoxLayout*>(box->layout());
        for (const std::int64_t id : report.weak) {
            if (const auto it = byId.find(id); it != byId.end()) {
                addRow(layout, *it->second, detailOf(*it->second), false);
            }
        }
    }
    // Reused
    {
        int count = 0;
        for (const auto& group : report.reused) {
            count += static_cast<int>(group.size());
        }
        QWidget* box = addSection(SecuritySection::Reused, "copy", "Reused passwords",
                                  "One leak unlocks all of them. Give each its own password.", count);
        auto* layout = static_cast<QVBoxLayout*>(box->layout());
        for (const auto& group : report.reused) {
            auto* label = new QLabel(QString("The same password, used %1 times:").arg(group.size()), box);
            label->setObjectName("welcomeSectionTitle");
            layout->addSpacing(4);
            layout->addWidget(label);
            for (const std::int64_t id : group) {
                if (const auto it = byId.find(id); it != byId.end()) {
                    addRow(layout, *it->second, detailOf(*it->second), false);
                }
            }
        }
    }
    // Old
    {
        QWidget* box = addSection(SecuritySection::Old, "clock", "Old passwords",
                                  "Not changed in over a year. Changing them limits the harm of a leak nobody noticed.",
                                  static_cast<int>(report.old.size()));
        auto* layout = static_cast<QVBoxLayout*>(box->layout());
        for (const std::int64_t id : report.old) {
            if (const auto it = byId.find(id); it != byId.end()) {
                addRow(layout, *it->second,
                       QString("Password set %1 ago").arg(ageText(now - core::password_date(*it->second))), false);
            }
        }
    }
    // No password
    {
        QWidget* box = addSection(SecuritySection::NoPassword, "key-round", "Without a password",
                                  "Fine for a note or a sign-in by link; otherwise add the password.",
                                  static_cast<int>(report.no_password.size()));
        auto* layout = static_cast<QVBoxLayout*>(box->layout());
        for (const std::int64_t id : report.no_password) {
            if (const auto it = byId.find(id); it != byId.end()) {
                addRow(layout, *it->second, detailOf(*it->second), true);
            }
        }
    }
    scroll_->verticalScrollBar()->setValue(keep);  // a refresh doesn't jump back to the top
}

void SecurityPage::showSection(SecuritySection section) {
    // After the page has been laid out (it may have only just been shown), scroll to the section.
    QTimer::singleShot(0, this, [this, section] {
        for (const auto& [which, widget] : anchors_) {
            if (which == section) {
                sections_->activate();         // place the new sections now, not on the next pass
                body_->layout()->activate();
                body_->resize(scroll_->viewport()->width(), body_->layout()->sizeHint().height());
                scroll_->verticalScrollBar()->setValue(widget->mapTo(body_, QPoint(0, 0)).y() - 16);
                return;
            }
        }
    });
}

void SecurityPage::clear() {
    anchors_.clear();
    while (QLayoutItem* item = sections_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    summary_->clear();
}

}  // namespace vault::ui
