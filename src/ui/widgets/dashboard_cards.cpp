#include "ui/widgets/dashboard_cards.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <cmath>

#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/typography.h"
#include "ui/widgets/elided_label.h"

namespace vault::ui {

namespace {

// The word under the score, and its colour.
QString scoreWord(int score) {
    return score >= 80 ? QString("Secure") : score >= 50 ? QString("Fair") : QString("At risk");
}
QColor scoreColour(int score) {
    return QColor(score >= 80 ? palette::kColorCyan : score >= 50 ? palette::kWarning : palette::kDanger);
}

QLabel* cardTitle(const QString& iconName, const QString& text, QWidget* parent, QHBoxLayout*& line) {
    auto* icon = new QLabel(parent);
    icon->setPixmap(iconPixmap(iconName, QColor(palette::kColorPrimary), 20));
    auto* title = new QLabel(text, parent);
    title->setObjectName("cardTitle");
    line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(10);
    line->addWidget(icon);
    line->addWidget(title, 1);
    return title;
}

// A checklist line: a tick (fine) or an amber mark (needs a look), and its text.
void setCheck(QLabel* icon, QLabel* text, bool fine, const QString& words) {
    icon->setPixmap(iconPixmap(fine ? "circle-check" : "circle-exclamation-point", QColor(fine ? palette::kColorPrimary : palette::kWarning), 18));
    text->setText(words);
}

}  // namespace

// --- HealthRing ---

HealthRing::HealthRing(QWidget* parent) : QWidget(parent) {
    setMinimumSize(150, 104);
    fill_ = new QVariantAnimation(this);
    fill_->setDuration(motion::kShowpiece);
    fill_->setEasingCurve(motion::easing());
    connect(fill_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        shown_ = value.toReal();
        update();
    });
}

void HealthRing::setScore(std::optional<int> score, bool checking) {
    checking_ = checking;
    const bool first = !score_ && score;
    score_ = score;
    const qreal target = score ? *score : 0;
    fill_->stop();
    if (motion::enabled() && isVisible() && target != shown_) {
        fill_->setStartValue(first ? 0.0 : shown_);  // the first score fills up from empty
        fill_->setEndValue(target);
        fill_->start();
    } else {
        shown_ = target;
    }
    update();
}

void HealthRing::clear() {
    fill_->stop();
    score_.reset();
    checking_ = false;
    shown_ = 0;
    update();
}

void HealthRing::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal pen = 12;
    const qreal side = std::min<qreal>(width() - pen, (height() - pen / 2) * 2 * 0.86);
    const QRectF arcRect((width() - side) / 2, pen / 2 + 2, side, side);
    constexpr int kStart = 200 * 16;  // a 220° arc, open at the bottom (Qt: degrees * 16, anticlockwise)
    constexpr int kSpan = -220 * 16;

    QPen track(glass::swatch("glass-line"), pen, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(track);
    painter.drawArc(arcRect, kStart, kSpan);

    if (score_ && shown_ > 0.5) {
        const QColor colour = scoreColour(*score_);
        QConicalGradient gradient(arcRect.center(), 200);
        gradient.setColorAt(0.0, QColor(palette::kColorPrimary));
        gradient.setColorAt(0.61, colour);
        gradient.setColorAt(1.0, QColor(palette::kColorPrimary));
        QPen value(QBrush(score_ >= 80 ? QBrush(gradient) : QBrush(colour)), pen, Qt::SolidLine, Qt::RoundCap);
        painter.setPen(value);
        painter.drawArc(arcRect, kStart, static_cast<int>(std::lround(kSpan * shown_ / 100.0)));
    }

    // The score and its word, in the ring's middle.
    const QRectF middle(arcRect.left(), arcRect.top() + side * 0.22, side, side * 0.36);
    painter.setFont(uiFont(type::kSection));
    painter.setPen(QColor(palette::kTextPrimary));
    const QString number = score_ ? QString("%1%").arg(static_cast<int>(std::lround(shown_))) : QString::fromUtf8("—");
    painter.drawText(middle, Qt::AlignHCenter | Qt::AlignBottom, number);
    painter.setFont(uiFont(type::kCaption));
    QString word;
    QColor wordColour(palette::kTextMuted);
    if (checking_) {
        word = QString::fromUtf8("Checking…");
    } else if (score_) {
        word = scoreWord(*score_);
        wordColour = scoreColour(*score_);
    } else {
        word = "No passwords yet";
    }
    painter.setPen(wordColour);
    painter.drawText(QRectF(middle.left(), middle.bottom() + 2, middle.width(), 20), Qt::AlignHCenter | Qt::AlignTop, word);
}

// --- VaultHealthCard ---

VaultHealthCard::VaultHealthCard(QWidget* parent) : QWidget(parent) {
    QHBoxLayout* titleLine = nullptr;
    cardTitle("shield-check", "Vault Health", this, titleLine);
    ring_ = new HealthRing(this);

    auto checkLine = [this](QLabel*& icon, QLabel*& text, QWidget* host) {
        icon = new QLabel(host);
        text = new ElidedLabel(QString(), host);
        text->setObjectName("healthCheck");
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(10);
        line->addWidget(icon);
        line->addWidget(text, 1);
        return line;
    };
    QLabel* encryptedIcon = nullptr;
    QLabel* encryptedText = nullptr;
    auto* checks = new QVBoxLayout;
    checks->setSpacing(8);
    checks->addLayout(checkLine(masterIcon_, masterText_, this));
    checks->addLayout(checkLine(encryptedIcon, encryptedText, this));
    checks->addLayout(checkLine(lockIcon_, lockText_, this));
    setCheck(encryptedIcon, encryptedText, true, "Database encrypted (XChaCha20)");

    // "No security issues" or "N issues found ›": a button, so it can open the Security page.
    issuesRow_ = new QPushButton(this);
    issuesRow_->setObjectName("attentionRow");
    issuesRow_->setCursor(Qt::PointingHandCursor);
    issuesIcon_ = new QLabel(issuesRow_);
    issuesText_ = new ElidedLabel(QString(), issuesRow_);
    issuesText_->setObjectName("healthCheck");
    auto* issuesLine = new QHBoxLayout(issuesRow_);
    issuesLine->setContentsMargins(0, 2, 0, 2);
    issuesLine->setSpacing(10);
    issuesLine->addWidget(issuesIcon_);
    issuesLine->addWidget(issuesText_, 1);
    checks->addWidget(issuesRow_);
    connect(issuesRow_, &QPushButton::clicked, this, &VaultHealthCard::issuesRequested);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    layout->addLayout(titleLine);
    layout->addWidget(ring_, 1);
    layout->addLayout(checks);
    clear();
}

void VaultHealthCard::setState(const HealthState& state) {
    ring_->setScore(state.score, state.checking);
    const bool strongMaster = state.master && *state.master >= core::Strength::Strong;
    setCheck(masterIcon_, masterText_, strongMaster || !state.master,
             !state.master ? QString("Master password checked at unlock")
             : strongMaster ? QString("Strong master password")
                            : QString("Master password could be stronger"));
    if (!state.master) {
        masterIcon_->setPixmap(iconPixmap("circle-check", QColor(palette::kTextMuted), 18));
    }
    setCheck(lockIcon_, lockText_, state.autoLockMinutes > 0,
             state.autoLockMinutes > 0 ? QString("Auto-lock enabled (%1 min)").arg(state.autoLockMinutes)
                                       : QString("Auto-lock is off"));
    const bool fine = state.issues == 0;
    if (state.checking && fine) {
        issuesIcon_->setPixmap(iconPixmap("circle-check", QColor(palette::kTextMuted), 18));
        issuesText_->setText(QString::fromUtf8("Looking for security issues…"));
    } else {
        setCheck(issuesIcon_, issuesText_, fine,
                 fine ? QString("No security issues")
                      : QString::fromUtf8("%1 %2 need a look  ›").arg(state.issues).arg(state.issues == 1 ? "credential" : "credentials"));
    }
    issuesRow_->setEnabled(!fine);
    issuesRow_->setToolTip(fine ? QString() : QString("Open the Security page"));
}

void VaultHealthCard::clear() {
    ring_->clear();
    HealthState none;
    none.checking = false;
    setState(none);
    masterText_->setText(QString());
    lockText_->setText(QString());
    issuesText_->setText(QString());
}

// --- QuickActionsCard ---

QuickActionsCard::QuickActionsCard(QWidget* parent) : QWidget(parent) {
    QHBoxLayout* titleLine = nullptr;
    cardTitle("zap", "Quick Actions", this, titleLine);
    auto tile = [this](const QString& iconName, const QString& text, const QString& tip) {
        auto* button = new QPushButton(icon(iconName, QColor(palette::kColorSky), 22), text, this);
        button->setObjectName("quickAction");
        button->setIconSize(QSize(22, 22));
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tip);
        button->setMinimumHeight(52);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        return button;
    };
    QPushButton* add = tile("plus", "Add Credential", "New credential (Ctrl+N)");
    QPushButton* generate = tile("zap", "Generate", "Open the Password Generator");
    QPushButton* security = tile("shield", "Security", "Weak, reused and old passwords");
    QPushButton* lock = tile("lock", "Lock Vault", "Lock now (Ctrl+L)");
    connect(add, &QPushButton::clicked, this, &QuickActionsCard::addRequested);
    connect(generate, &QPushButton::clicked, this, &QuickActionsCard::generateRequested);
    connect(security, &QPushButton::clicked, this, &QuickActionsCard::securityRequested);
    connect(lock, &QPushButton::clicked, this, &QuickActionsCard::lockRequested);

    auto* grid = new QGridLayout;
    grid->setSpacing(10);
    grid->addWidget(add, 0, 0);
    grid->addWidget(generate, 0, 1);
    grid->addWidget(security, 1, 0);
    grid->addWidget(lock, 1, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(12);
    layout->addLayout(titleLine);
    layout->addLayout(grid, 1);
}

// --- InsightsCard ---

InsightsCard::InsightsCard(QWidget* parent) : QWidget(parent) {
    QHBoxLayout* titleLine = nullptr;
    cardTitle("chart-column", "Insights", this, titleLine);
    auto* more = new QPushButton(icon("chevron-right", QColor(palette::kTextSecondary), 18), QString(), this);
    more->setObjectName("cardArrow");
    more->setCursor(Qt::PointingHandCursor);
    more->setToolTip("Open the Security page");
    titleLine->addWidget(more);
    connect(more, &QPushButton::clicked, this, &InsightsCard::securityRequested);

    rows_ = new QWidget(this);
    rowsLayout_ = new QVBoxLayout(rows_);
    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(4);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    layout->addLayout(titleLine);
    layout->addWidget(rows_);
    layout->addStretch(1);
}

void InsightsCard::setReport(const core::AuditReport& report, bool checking) {
    while (QLayoutItem* item = rowsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    struct Line {
        SecuritySection section;
        const char* iconName;
        QString text;
    };
    std::vector<Line> lines;
    const int weak = static_cast<int>(report.weak.size());
    if (weak > 0) {
        lines.push_back({SecuritySection::Weak, "shield-exclamation-point",
                         QString("%1 weak %2").arg(weak).arg(weak == 1 ? "password" : "passwords")});
    }
    for (const auto& group : report.reused) {
        lines.push_back({SecuritySection::Reused, "copy",
                         QString("1 password used %1 times").arg(group.size())});
        if (lines.size() >= 4) {
            break;
        }
    }
    const int old = static_cast<int>(report.old.size());
    if (old > 0) {
        lines.push_back({SecuritySection::Old, "clock",
                         QString("%1 not changed in over a year").arg(old)});
    }
    const int none = static_cast<int>(report.no_password.size());
    if (none > 0) {
        lines.push_back({SecuritySection::NoPassword, "key-round",
                         QString("%1 without a password").arg(none)});
    }

    if (lines.empty()) {
        // As in the reference: a calm, blue-edged note.
        auto* note = new QFrame(rows_);
        note->setObjectName("insightsFine");
        auto* icon = new QLabel(note);
        icon->setPixmap(iconPixmap(checking ? "hourglass" : "circle-check", QColor(palette::kColorPrimary), 26));
        auto* title = new QLabel(checking ? QString::fromUtf8("Checking your passwords…")
                                          : report.with_password + static_cast<int>(report.no_password.size()) == 0
                                              ? QString("Nothing to check yet")
                                              : QString("Your vault is in great shape!"),
                                 note);
        title->setObjectName("insightsFineTitle");
        auto* text = new QLabel(checking ? QString("Insights appear in a moment.")
                                         : report.with_password + static_cast<int>(report.no_password.size()) == 0
                                             ? QString("Add a credential to see insights.")
                                             : QString("No actions needed."),
                                note);
        text->setObjectName("insightsFineText");
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(title);
        words->addWidget(text);
        auto* line = new QHBoxLayout(note);
        line->setContentsMargins(14, 12, 14, 12);
        line->setSpacing(12);
        line->addWidget(icon);
        line->addLayout(words, 1);
        rowsLayout_->addWidget(note);
        return;
    }
    for (const Line& line : lines) {
        auto* row = new QPushButton(rows_);
        row->setObjectName("attentionRow");
        row->setCursor(Qt::PointingHandCursor);
        row->setMinimumHeight(30);
        auto* iconLabel = new QLabel(row);
        iconLabel->setPixmap(iconPixmap(line.iconName, QColor(palette::kWarning), 16));
        auto* text = new ElidedLabel(line.text, row);
        text->setObjectName("attentionText");
        auto* arrow = new QLabel(row);
        arrow->setPixmap(iconPixmap("chevron-right", QColor(palette::kTextMuted), 14));
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 6, 6, 6);
        rowLayout->setSpacing(10);
        rowLayout->addWidget(iconLabel);
        rowLayout->addWidget(text, 1);
        rowLayout->addWidget(arrow);
        const SecuritySection section = line.section;
        connect(row, &QPushButton::clicked, this, [this, section] { emit sectionRequested(section); });
        rowsLayout_->addWidget(row);
    }
}

void InsightsCard::clear() {
    while (QLayoutItem* item = rowsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

}  // namespace vault::ui
