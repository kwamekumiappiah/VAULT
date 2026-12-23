#include "ui/widgets/security_cards.h"
#include "ui/text.h"

#include <QApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>

#include "core/vault_stats.h"  // time_ago
#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/typography.h"
#include "ui/widgets/dashboard_cards.h"
#include "ui/widgets/elided_label.h"

namespace vault::ui {

namespace {

// A card's title line: a blue icon and the title.
QHBoxLayout* titleLine(const QString& iconName, const QString& text, QWidget* parent) {
    auto* icon = new QLabel(parent);
    icon->setPixmap(iconPixmap(iconName, QColor(palette::kColorSky), 20));
    auto* title = new QLabel(text, parent);
    title->setObjectName("cardTitle");
    auto* line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(10);
    line->addWidget(icon);
    line->addWidget(title, 1);
    return line;
}

// The arrow with a question mark, saying "point here to read more", but only while tooltips
// are on (Settings → General → Show tooltips). AppWindow switches every such widget back to the
// plain arrow when they are turned off, and keeps "vaultTooltipsOff" on the application.
void setHelpCursor(QWidget* widget) {
    widget->setProperty("helpCursor", true);
    if (qApp->property("vaultTooltipsOff").toBool()) {
        widget->unsetCursor();
    } else {
        widget->setCursor(Qt::WhatsThisCursor);
    }
}

// An (i) with a tooltip.
QLabel* infoMark(const QString& tip, QWidget* parent) {
    auto* info = new QLabel(parent);
    info->setPixmap(iconPixmap("info", QColor(palette::kColorSky), 18));
    info->setToolTip(tip);
    setHelpCursor(info);
    return info;
}

// An icon in a small rounded square (the tiles' and rows' leading icons).
QLabel* iconTile(const QString& iconName, int box, int size, QWidget* parent) {
    auto* tile = new QLabel(parent);
    tile->setObjectName("securityIconTile");
    tile->setFixedSize(box, box);
    tile->setAlignment(Qt::AlignCenter);
    tile->setPixmap(iconPixmap(iconName, QColor(palette::kColorSky), size));
    return tile;
}



// "85.7%" from tenths of a percent.
QString percentText(int tenths) {
    return QString("%1.%2%").arg(tenths / 10).arg(tenths % 10);
}

// A small round dot in `colour`, for the chart's legend.
QPixmap dot(const QColor& colour, qreal dpr) {
    const int side = 12;
    QPixmap pixmap(QSize(side, side) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour);
    painter.drawEllipse(QRectF(1, 1, side - 2, side - 2));
    return pixmap;
}

// The stylesheet colours a label by its "tone" (theme.cpp): success, warning, danger, muted...
void setTone(QWidget* label, const char* tone) {
    if (label->property("tone").toString() == QLatin1String(tone)) {
        return;
    }
    label->setProperty("tone", QString::fromLatin1(tone));
    label->style()->unpolish(label);
    label->style()->polish(label);
}

const char* stateTone(core::CheckState state) {
    switch (state) {
    case core::CheckState::Pass: return "success";
    case core::CheckState::Warn: return "warning";
    case core::CheckState::Fail: return "danger";
    case core::CheckState::Pending: break;
    }
    return "muted";
}

QColor stateColour(core::CheckState state) {
    switch (state) {
    case core::CheckState::Pass: return QColor(palette::kSuccess);
    case core::CheckState::Warn: return QColor(palette::kWarning);
    case core::CheckState::Fail: return QColor(palette::kDanger);
    case core::CheckState::Pending: break;
    }
    return QColor(palette::kTextMuted);
}

const char* stateIcon(core::CheckState state) {
    switch (state) {
    case core::CheckState::Pass: return "circle-check";
    case core::CheckState::Warn: return "circle-exclamation-point";
    case core::CheckState::Fail: return "triangle-exclamation-point";
    case core::CheckState::Pending: break;
    }
    return "hourglass";
}

}  // namespace

// --- SecurityStatTile ---

SecurityStatTile::SecurityStatTile(const QString& iconName, const QString& label, QWidget* parent) : QWidget(parent) {
    QLabel* icon = iconTile(iconName, 48, 26, this);
    auto* caption = new ElidedLabel(label, this);
    caption->setObjectName("securityTileLabel");
    value_ = new ElidedLabel(QString(), this);
    value_->setObjectName("securityTileValue");
    info_ = infoMark(QString(), this);
    info_->hide();

    auto* words = new QVBoxLayout;
    words->setSpacing(2);
    words->addStretch();
    words->addWidget(caption);
    words->addWidget(value_);
    words->addStretch();
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 12, 12, 12);
    layout->setSpacing(14);
    layout->addWidget(icon, 0, Qt::AlignVCenter);
    layout->addLayout(words, 1);
    layout->addWidget(info_, 0, Qt::AlignTop);
}

void SecurityStatTile::setValue(const QString& text, const char* tone) {
    value_->setText(text);
    setTone(value_, tone);
}

void SecurityStatTile::setInfo(const QString& tip) {
    info_->setToolTip(tip);
    info_->setVisible(!tip.isEmpty());
}

// --- SecurityScoreCard ---

SecurityScoreCard::SecurityScoreCard(QWidget* parent) : QWidget(parent) {
    QHBoxLayout* title = titleLine("shield-check", Text::tr("Security Score"), this);
    title->addWidget(infoMark(Text::tr("The share of checked passwords that are Good or better and not used anywhere else.\n"
                              "VAULT checks them on this PC only, one at a time: nothing is sent anywhere,\n"
                              "and no password is kept after it is checked."),
                              this));
    ring_ = new HealthRing(this);
    ring_->setMinimumSize(220, 180);
    text_ = new QLabel(this);
    text_->setObjectName("securityScoreText");
    text_->setAlignment(Qt::AlignCenter);
    text_->setWordWrap(true);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 20, 18);
    layout->setSpacing(8);
    layout->addLayout(title);
    layout->addWidget(ring_, 1);
    layout->addWidget(text_);
}

void SecurityScoreCard::setState(const SecurityState& state) {
    const core::AuditReport& report = state.report;
    const bool checking = report.checking();
    ring_->setScore(report.score, checking);
    QString text;
    if (checking) {
        text = Text::tr("Checking your passwords on this PC…\n%1 of %2 done.")
                   .arg(report.checked + static_cast<int>(report.unreadable.size()))
                   .arg(report.with_password);
    } else if (!report.score) {
        text = report.total == 0 ? QString(Text::tr("Add a credential to see your score."))
                                 : QString(Text::tr("Add passwords to your credentials\nto see your score."));
    } else {
        const bool nothingToDo = core::recommendations(report).empty();
        switch (core::health_level(*report.score)) {
        case core::HealthLevel::Excellent:
            text = nothingToDo ? QString(Text::tr("Your vault is in great shape!\nNothing needs doing right now."))
                               : QString(Text::tr("Your vault is in great shape!\nOnly a few minor improvements\nare recommended."));
            break;
        case core::HealthLevel::Good:
            text = QString(Text::tr("Your vault is in good shape.\nA few passwords could be safer."));
            break;
        case core::HealthLevel::Fair:
            text = QString(Text::tr("Some passwords need attention.\nStart with the recommendations below."));
            break;
        case core::HealthLevel::AtRisk:
            text = QString(Text::tr("Many passwords are weak or reused.\nFix the top recommendations first."));
            break;
        }
    }
    text_->setText(text);
}

void SecurityScoreCard::clear() {
    ring_->clear();
    text_->clear();
}

// --- SecurityChecksCard ---

SecurityChecksCard::SecurityChecksCard(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(0);
    QHBoxLayout* title = titleLine("shield-check", Text::tr("Security Checks"), this);
    title->addWidget(infoMark(Text::tr("How VAULT itself is protected and set up (not your individual passwords).\n"
                              "Green: fine. Amber: could be better. Red: something is wrong.\n"
                              "Point at any row for details."),
                              this));
    title->addStretch();
    auto* settingsLink = new QPushButton(Text::tr("Security settings"), this);
    settingsLink->setObjectName("securityLink");
    settingsLink->setCursor(Qt::PointingHandCursor);
    settingsLink->setToolTip(Text::tr("Auto-lock, clipboard clearing, how long a shown password stays visible, privacy and "
                             "the recovery key."));
    connect(settingsLink, &QPushButton::clicked, this, &SecurityChecksCard::settingsRequested);
    title->addWidget(settingsLink);
    layout->addLayout(title);
    layout->addSpacing(10);

    const char* const icons[] = {"lock-keyhole", "shield-keyhole", "lock", "fingerprint-pattern", "database",
                                 "life-buoy", "hard-drive"};
    const QString tips[] = {
        Text::tr("The password that opens VAULT. It was scored as you unlocked; only the level is kept, never the password.\n"
        "Green: Strong or better. Amber: it could be guessed more easily; use Change Master Password."),
        Text::tr("Every credential in your vault file is encrypted with XChaCha20-Poly1305, using a key made from your\n"
        "master password. Without that password the file is unreadable. This is always on."),
        Text::tr("VAULT locks itself after a while without use, so nobody can open your vault if you leave your PC.\n"
        "Amber: auto-lock is off. Turn it on in Security Settings."),
        Text::tr("Whether two or more credentials share the same password. If one site leaks it, every account using it\n"
        "is open. Amber: some passwords are reused; Review them under Security Recommendations."),
        Text::tr("Whether every stored password still decrypts correctly. The encryption also works as a seal: if even one\n"
        "byte is damaged (a failing disk, a bad copy, tampering), it fails instead of giving a wrong password.\n"
        "Red: some passwords could not be decrypted; restore them from a backup or set new ones."),
        Text::tr("A long code, shown once, that opens your vault if you ever forget the master password. Without it, a\n"
        "forgotten master password means the vault can't be opened by anyone, you included.\n"
        "Amber: none is set up yet. Use Set Up Recovery Key, then keep the code somewhere safe, away from this PC."),
        Text::tr("A copy of your vault kept away from this PC (a USB stick, another disk), in case the disk fails or the file\n"
        "is lost. It stays encrypted and opens with the master password the vault had when it was made.\n"
        "Amber: no backup in the last 30 days. Use Settings → Data & Maintenance → Backup Vault."),
    };
    static_assert(std::size(icons) == std::tuple_size_v<decltype(rows_)>);
    static_assert(std::size(tips) == std::tuple_size_v<decltype(rows_)>);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (i > 0) {  // lines between the rows only, none under the title
            auto* line = new QFrame(this);
            line->setObjectName("divider");
            line->setFixedHeight(1);
            layout->addWidget(line);
        }

        Row& row = rows_[i];
        auto* host = new QWidget(this);
        row.name = new ElidedLabel(QString(), host);
        row.name->setObjectName("securityCheckName");
        row.status = new QWidget(host);
        row.statusIcon = new QLabel(row.status);
        row.statusText = new QLabel(row.status);
        row.statusText->setObjectName("securityCheckState");
        auto* statusLayout = new QHBoxLayout(row.status);
        statusLayout->setContentsMargins(0, 0, 0, 0);
        statusLayout->setSpacing(6);
        statusLayout->addWidget(row.statusIcon);
        statusLayout->addWidget(row.statusText);
        host->setToolTip(tips[i]);
        setHelpCursor(host);  // there is something to read here
        auto* rowLayout = new QHBoxLayout(host);
        rowLayout->setContentsMargins(0, 6, 0, 6);
        rowLayout->setSpacing(12);
        rowLayout->addWidget(iconTile(icons[i], 32, 18, host));
        rowLayout->addWidget(row.name, 1);
        rowLayout->addWidget(row.status);
        layout->addWidget(host, 1);
    }
    clear();
}

void SecurityChecksCard::setRow(Row& row, core::CheckState state, const QString& word) {
    const QString key = QString("%1|%2").arg(static_cast<int>(state)).arg(word);
    if (key == row.shown) {
        return;
    }
    if (!row.shown.isEmpty()) {
        crossFade(row.status);  // the old icon and word fade into the new ones
    }
    row.shown = key;
    const QColor colour = stateColour(state);
    row.statusIcon->setPixmap(iconPixmap(stateIcon(state), colour, 18));
    row.statusText->setText(word);
    setTone(row.statusText, stateTone(state));
}

void SecurityChecksCard::setState(const SecurityState& state) {
    const core::SecurityChecks checks =
        core::security_checks(state.report, state.master, state.autoLockMinutes, state.recoveryKey);

    rows_[0].name->setText(Text::tr("Master password strength"));
    setRow(rows_[0], checks.master,
           checks.master == core::CheckState::Pending ? QString(Text::tr("Not known"))
           : checks.master == core::CheckState::Pass  ? (*state.master >= core::Strength::VeryStrong ? QString(Text::tr("Very strong"))
                                                                                                   : QString(Text::tr("Strong")))
                                                      : QString(Text::tr("Could be stronger")));

    rows_[1].name->setText(Text::tr("Database encryption (XChaCha20)"));
    setRow(rows_[1], checks.encryption, Text::tr("Enabled"));

    rows_[2].name->setText(state.autoLockMinutes > 0 ? QString(Text::tr("Auto-lock (%1 min)")).arg(state.autoLockMinutes)
                                                     : QString(Text::tr("Auto-lock")));
    setRow(rows_[2], checks.auto_lock, checks.auto_lock == core::CheckState::Pass ? QString(Text::tr("Enabled")) : QString(Text::tr("Off")));

    rows_[3].name->setText(Text::tr("Password uniqueness"));
    const int reused = state.report.reused_count();
    setRow(rows_[3], checks.uniqueness,
           checks.uniqueness == core::CheckState::Pass   ? QString(Text::tr("No duplicates"))
           : checks.uniqueness == core::CheckState::Warn ? QString(Text::tr("%1 reused")).arg(reused)
                                                         : Text::tr("Checking…"));

    rows_[4].name->setText(Text::tr("Data integrity"));
    const int unreadable = static_cast<int>(state.report.unreadable.size());
    setRow(rows_[4], checks.integrity,
           checks.integrity == core::CheckState::Pass ? QString(Text::tr("Verified")) : QString(Text::tr("%1 unreadable")).arg(unreadable));
    rows_[4].status->setToolTip(unreadable > 0 ? Text::tr("%n password(s) could not be decrypted. Restore them from a backup "
                                                          "or set a new password.", nullptr, unreadable)
                                               : QString());

    rows_[5].name->setText(Text::tr("Recovery key"));
    setRow(rows_[5], checks.recovery,
           checks.recovery == core::CheckState::Pass ? QString(Text::tr("Set up")) : QString(Text::tr("Not set up")));

    rows_[6].name->setText(Text::tr("Backup"));
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    setRow(rows_[6], core::backup_check(state.lastBackupAt, now),
           state.lastBackupAt > 0 ? timeAgo(state.lastBackupAt, now)
                                  : QString(Text::tr("None yet")));
}

void SecurityChecksCard::clear() {
    for (Row& row : rows_) {
        row.shown.clear();
        row.statusIcon->clear();
        row.statusText->clear();
        row.status->setToolTip(QString());
    }
}

// --- SecurityActionsCard ---

SecurityActionsCard::SecurityActionsCard(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(10);
    layout->addLayout(titleLine("zap", Text::tr("Quick Actions"), this));
    layout->addSpacing(4);

    auto add = [this, layout](const QString& iconName, const QString& text, const QString& tip, bool primary) {
        // Fix Top Issue with nothing to fix stays blue-iconed like the others, not grey.
        auto* button = new QPushButton(icon(iconName, QColor(primary ? palette::kTextOnAccent : palette::kColorSky), 20,
                                            &palette::kColorSky),
                                       text, this);
        button->setObjectName("securityAction");
        button->setProperty("primary", primary);
        button->setIconSize(QSize(20, 20));
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tip);
        button->setMinimumHeight(44);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        layout->addWidget(button, 1);
        return button;
    };
    fix_ = add("wrench", Text::tr("Fix Top Issue"), QString(), true);
    QPushButton* master = add("key-round", Text::tr("Change Master Password"),
                              Text::tr("Change the password that opens VAULT. Your credentials stay as they are."), false);
    QPushButton* generator = add("dices", Text::tr("Password Generator"), Text::tr("Make a strong, random new password."), false);
    recovery_ = add("life-buoy", Text::tr("Set Up Recovery Key"), QString(), false);
    connect(fix_, &QPushButton::clicked, this, [this] {
        if (!fixFilter_.isEmpty()) {
            emit reviewRequested(fixFilter_);
        }
    });
    connect(master, &QPushButton::clicked, this, &SecurityActionsCard::changeMasterRequested);
    connect(generator, &QPushButton::clicked, this, &SecurityActionsCard::generatorRequested);
    connect(recovery_, &QPushButton::clicked, this, &SecurityActionsCard::recoveryKeyRequested);
    clear();
}

namespace {
// The recovery key action: what it does depends on whether one is set up.
void showRecoveryAction(QPushButton* button, bool hasKey) {
    button->setIcon(icon(hasKey ? "rotate-ccw-key" : "life-buoy", QColor(palette::kColorSky), 20));
    button->setText(hasKey ? QString(Text::tr("Replace Recovery Key")) : QString(Text::tr("Set Up Recovery Key")));
    button->setToolTip(hasKey ? QString(Text::tr("Make a new recovery key. The old code stops working at once."))
                              : QString(Text::tr("A long code, shown once, that opens your vault if you forget the master "
                                        "password.")));
}
}  // namespace

void SecurityActionsCard::setState(const SecurityState& state) {
    showRecoveryAction(recovery_, state.recoveryKey);
    const std::vector<core::RecommendationItem> items = core::recommendations(state.report);
    if (items.empty()) {
        fixFilter_.clear();
        const bool checking = state.report.checking();
        fix_->setText(checking ? Text::tr("Checking…") : QString(Text::tr("Nothing to Fix")));
        fix_->setToolTip(checking ? QString(Text::tr("Your passwords are still being checked."))
                                  : QString(Text::tr("No recommendations right now. Well done.")));
        fix_->setEnabled(false);
        return;
    }
    // The first recommendation is the most important one (core::recommendations).
    const core::RecommendationItem& top = items.front();
    fixFilter_ = QString::fromLatin1(core::review_filter(top.kind));
    QString what;
    switch (top.kind) {
    case core::Recommendation::UpdateReused:   what = Text::tr("the reused passwords"); break;
    case core::Recommendation::StrengthenWeak: what = Text::tr("the weak passwords"); break;
    case core::Recommendation::ImproveFair:    what = Text::tr("the fair passwords"); break;
    case core::Recommendation::ChangeOld:      what = Text::tr("the passwords not changed in over a year"); break;
    case core::Recommendation::AddPasswords:   what = Text::tr("the credentials without a password"); break;
    case core::Recommendation::AddWebsites:    what = Text::tr("the credentials without a website"); break;
    }
    fix_->setText(Text::tr("Fix Top Issue"));
    fix_->setToolTip(QString(Text::tr("Show %1 in the vault (%2 in all): the most important thing to fix right now."))
                         .arg(what).arg(top.count));
    fix_->setEnabled(true);
}

void SecurityActionsCard::clear() {
    showRecoveryAction(recovery_, false);
    fixFilter_.clear();
    fix_->setText(Text::tr("Fix Top Issue"));
    fix_->setToolTip(QString());
    fix_->setEnabled(false);
}

// --- OverviewRing ---

OverviewRing::OverviewRing(QWidget* parent) : QWidget(parent) {
    setMinimumSize(150, 150);
    move_ = new QVariantAnimation(this);
    move_->setEasingCurve(motion::easing());
    move_->setStartValue(0.0);
    move_->setEndValue(1.0);
    connect(move_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const qreal t = value.toReal();
        for (int i = 0; i < kParts; ++i) {
            shown_[i] = from_[i] + (target_[i] - from_[i]) * t;
        }
        update();
    });
}

QColor OverviewRing::partColour(int part) {
    switch (part) {
    case 0: return QColor(palette::kSuccess);        // strong
    case 1: return QColor(palette::kColorSky);       // fair
    case 2: return QColor(palette::kWarning);        // weak
    case 3: return QColor(palette::kDanger);         // reused
    case 4: return QColor(palette::kTextMuted);      // no password
    case 5: return QColor(palette::kTextSecondary);  // unreadable
    default: return QColor(palette::kTextDisabled);  // not checked yet
    }
}

void OverviewRing::setBuckets(const core::PasswordBuckets& buckets) {
    const Values next{static_cast<qreal>(buckets.strong),      static_cast<qreal>(buckets.fair),
                      static_cast<qreal>(buckets.weak),        static_cast<qreal>(buckets.reused),
                      static_cast<qreal>(buckets.no_password), static_cast<qreal>(buckets.unreadable),
                      static_cast<qreal>(buckets.unchecked)};
    total_ = buckets.total();
    if (next == target_ && hasData_) {
        return;
    }
    const bool first = !hasData_ && total_ > 0;
    hasData_ = total_ > 0;
    move_->stop();
    from_ = first ? Values{} : shown_;  // the first time: the segments sweep round from nothing
    target_ = next;
    if (motion::enabled() && isVisible()) {
        move_->setDuration(first ? motion::kShowpiece : motion::kNormal);
        move_->start();
    } else {
        shown_ = target_;
    }
    update();
}

void OverviewRing::clear() {
    move_->stop();
    target_ = from_ = shown_ = Values{};
    total_ = 0;
    hasData_ = false;
    update();
}

void OverviewRing::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal pen = 16;
    const qreal side = std::min(width(), height()) - pen - 4;
    const QRectF rect((width() - side) / 2, (height() - side) / 2, side, side);

    painter.setPen(QPen(glass::swatch("glass-line"), pen));
    painter.drawEllipse(rect);

    // Each part's share of the whole circle. During the first sweep the parts grow from
    // nothing towards a fixed whole, so the ring fills round; afterwards they slide.
    qreal whole = 0;
    for (const qreal value : target_) {
        whole += value;
    }
    qreal sum = 0;
    for (const qreal value : shown_) {
        sum += value;
    }
    whole = std::max({whole, sum, 1.0});
    qreal start = 90.0;  // degrees, from the top, clockwise
    painter.setBrush(Qt::NoBrush);
    for (int i = 0; i < kParts; ++i) {
        const qreal span = 360.0 * shown_[i] / whole;
        if (span < 0.2) {
            continue;
        }
        painter.setPen(QPen(partColour(i), pen, Qt::SolidLine, Qt::FlatCap));
        painter.drawArc(rect, static_cast<int>(std::lround(start * 16)), static_cast<int>(-std::lround(span * 16)));
        start -= span;
    }

    painter.setPen(QColor(palette::kTextPrimary));
    painter.setFont(uiFont(type::kSection));
    const QRectF top(rect.left(), rect.top(), rect.width(), rect.height() / 2 + 6);
    painter.drawText(top, Qt::AlignHCenter | Qt::AlignBottom, QString::number(total_));
    painter.setPen(QColor(palette::kTextSecondary));
    painter.setFont(uiFont(type::kSecondary));
    painter.drawText(QRectF(rect.left(), top.bottom() + 2, rect.width(), 20), Qt::AlignHCenter | Qt::AlignTop,
                     Text::tr("Item(s)", "under a count", total_));
}

// --- OverviewCard ---

OverviewCard::OverviewCard(QWidget* parent) : QWidget(parent) {
    ring_ = new OverviewRing(this);
    legendHost_ = new QWidget(this);
    legend_ = new QVBoxLayout(legendHost_);
    legend_->setContentsMargins(0, 0, 0, 0);
    legend_->setSpacing(0);

    auto* body = new QHBoxLayout;
    body->setSpacing(28);
    body->addWidget(ring_, 0, Qt::AlignVCenter);
    body->addWidget(legendHost_, 1, Qt::AlignVCenter);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 24, 18);
    layout->setSpacing(12);
    QHBoxLayout* title = titleLine("chart-pie", Text::tr("Password Security Overview"), this);
    title->addWidget(infoMark(Text::tr("Every credential, counted once, by how safe its password is.\n"
                              "VAULT rates a password by its length and variety, and by the patterns attackers\n"
                              "try first: common passwords, words, keyboard runs (qwerty), sequences (1234),\n"
                              "repeats, dates and the site's own name. Reused comes first, whatever the strength.\n"
                              "Point at any row for details."),
                              this));
    layout->addLayout(title);
    layout->addLayout(body, 1);
}

void OverviewCard::setState(const SecurityState& state) {
    const core::PasswordBuckets buckets = core::password_buckets(state.report);
    ring_->setBuckets(buckets);

    while (QLayoutItem* item = legend_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    struct Part {
        int index;
        QString name;
        int count;
        bool always;  // shown even at 0 (the four of the design)
        QString tip;  // what it means, for people new to this
    };
    const Part parts[] = {
        {0, Text::tr("Strong"), buckets.strong, true,
         Text::tr("Rated Good or better, and not used for any other credential. Nothing to do.")},
        {1, Text::tr("Fair"), buckets.fair, true,
         Text::tr("Not terrible, but could be guessed with some effort, e.g. a word plus a year like \"Summer2024!\".\n"
         "Worth upgrading when you have time.")},
        {2, Text::tr("Weak"), buckets.weak, true,
         Text::tr("Easy to guess: short, very common, or built from obvious patterns, e.g. \"password1\".\n"
         "Change these first after any reused ones.")},
        {3, Text::tr("Reused"), buckets.reused, true,
         Text::tr("The same password as another credential, however strong it is. If one site leaks it, every\n"
         "account using it is open. Give each one its own password.")},
        {4, Text::tr("No password"), buckets.no_password, false,
         Text::tr("No password saved. Fine for a note or a site you sign in to by email link.")},
        {5, Text::tr("Unreadable"), buckets.unreadable, false,
         Text::tr("A password that could not be decrypted: the data is damaged (see Data integrity).")},
        {6, Text::tr("Checking"), buckets.unchecked, false,
         Text::tr("Not looked at yet. Passwords are checked on this PC, one at a time, right after unlocking or a change.")},
    };
    const int total = buckets.total();
    const qreal dpr = devicePixelRatioF();
    bool firstRow = true;
    for (const Part& part : parts) {
        if (!part.always && part.count == 0) {
            continue;
        }
        if (!firstRow) {
            auto* line = new QFrame(legendHost_);
            line->setObjectName("divider");
            line->setFixedHeight(1);
            legend_->addWidget(line);
        }
        firstRow = false;
        auto* row = new QWidget(legendHost_);
        row->setToolTip(part.tip);
        setHelpCursor(row);
        auto* mark = new QLabel(row);
        mark->setPixmap(dot(OverviewRing::partColour(part.index), dpr));
        const QString label = part.index == 6 ? Text::tr("Checking… (%1)").arg(part.count)
                                              : QString("%1 (%2)").arg(part.name).arg(part.count);
        auto* name = new ElidedLabel(label, row);
        name->setObjectName("overviewName");
        auto* share = new QLabel(percentText(core::percent_tenths(part.count, total)), row);
        share->setObjectName("overviewShare");
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 8, 0, 8);
        rowLayout->setSpacing(12);
        rowLayout->addWidget(mark);
        rowLayout->addWidget(name, 1);
        rowLayout->addWidget(share);
        legend_->addWidget(row);
    }
}

void OverviewCard::clear() {
    ring_->clear();
    while (QLayoutItem* item = legend_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

// --- RecommendationsCard ---

RecommendationsCard::RecommendationsCard(QWidget* parent) : QWidget(parent) {
    rows_ = new QWidget(this);
    rowsLayout_ = new QVBoxLayout(rows_);
    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(10);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 20, 18);
    layout->setSpacing(12);
    QHBoxLayout* title = titleLine("lightbulb", Text::tr("Security Recommendations"), this);
    title->addWidget(infoMark(Text::tr("What to fix, most important first. Review shows exactly those credentials in the vault:\n"
                              "fix each one and the recommendation shrinks or goes away.\n"
                              "Point at any row for details."),
                              this));
    layout->addLayout(title);
    layout->addWidget(rows_);
    layout->addStretch(1);
}

void RecommendationsCard::setState(const SecurityState& state) {
    const core::AuditReport& report = state.report;
    const std::vector<core::RecommendationItem> items = core::recommendations(report);
    const bool checking = report.checking();
    const int emptyState = !items.empty() ? -1 : checking ? 1 : report.total == 0 ? 2 : 0;

    const bool same = emptyState == shownState_ && items.size() == shown_.size() &&
                      std::equal(items.begin(), items.end(), shown_.begin(), [](const auto& a, const auto& b) {
                          return a.kind == b.kind && a.count == b.count;
                      });
    if (same && rowsLayout_->count() > 0) {
        return;
    }
    // A recommendation came or went (not just a count while checking): the list cross-fades.
    const bool kindsChanged = items.size() != shown_.size() || emptyState != shownState_ ||
                              !std::equal(items.begin(), items.end(), shown_.begin(),
                                          [](const auto& a, const auto& b) { return a.kind == b.kind; });
    if (kindsChanged && !checking && rowsLayout_->count() > 0) {
        crossFade(rows_);
    }
    shown_ = items;
    shownState_ = emptyState;
    while (QLayoutItem* item = rowsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    if (items.empty()) {
        auto* note = new QFrame(rows_);
        note->setObjectName("insightsFine");
        auto* icon = new QLabel(note);
        icon->setPixmap(iconPixmap(checking ? "hourglass" : "circle-check", QColor(palette::kColorPrimary), 26));
        auto* title = new QLabel(checking            ? Text::tr("Checking your passwords…")
                                 : report.total == 0 ? QString(Text::tr("Nothing to check yet"))
                                                     : QString(Text::tr("Nothing to fix right now")),
                                 note);
        title->setObjectName("insightsFineTitle");
        auto* text = new QLabel(checking            ? QString(Text::tr("Recommendations appear in a moment."))
                                : report.total == 0 ? QString(Text::tr("Add a credential to see recommendations."))
                                                    : QString(Text::tr("Every password is strong, unique and up to date.")),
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

    for (const core::RecommendationItem& item : items) {
        const int n = item.count;
        const char* iconName = "copy";
        QString title;
        QString detail;
        QString why;  // the tooltip: why it matters
        switch (item.kind) {
        case core::Recommendation::UpdateReused:
            iconName = "copy";
            title = Text::tr("Update reused passwords");
            detail = Text::tr("You have %n password(s) used across multiple accounts.", nullptr, n);
            why = Text::tr("If one site leaks a password you use elsewhere, attackers try it on your other accounts too.\nGive each credential its own password (the Password Generator makes one in a click).");
            break;
        case core::Recommendation::StrengthenWeak:
            iconName = "shield-exclamation-point";
            title = Text::tr("Strengthen weak passwords");
            detail = Text::tr("%n password(s) easy to guess.", nullptr, n);
            why = Text::tr("Short, common or patterned passwords are the first ones attackers try. Replace them with long,\nrandom ones.");
            break;
        case core::Recommendation::ImproveFair:
            iconName = "shield-half";
            title = Text::tr("Improve fair passwords");
            detail = Text::tr("%n password(s) could be stronger.", nullptr, n);
            why = Text::tr("Not weak, but guessable with some effort. Upgrade them when you have a moment.");
            break;
        case core::Recommendation::ChangeOld:
            iconName = "clock";
            title = Text::tr("Change old passwords");
            detail = Text::tr("%n password(s) not changed in over a year.", nullptr, n);
            why = Text::tr("A password that leaked without anyone noticing keeps working until it is changed. Changing\nolder ones limits that.");
            break;
        case core::Recommendation::AddPasswords:
            iconName = "key-round";
            title = Text::tr("Add missing passwords");
            detail = Text::tr("%n item(s) without a password.", nullptr, n);
            why = Text::tr("Maybe the password was never saved. Fine for notes or sites you sign in to by email link.");
            break;
        case core::Recommendation::AddWebsites:
            iconName = "link";
            title = Text::tr("Add missing website information");
            detail = Text::tr("%n item(s) without a website URL.", nullptr, n);
            why = Text::tr("Not a security risk: with the website saved, VAULT can open the site for you and you can tell\nsimilar logins apart.");
            break;
        }
        auto* row = new QFrame(rows_);
        row->setObjectName("recommendationRow");
        row->setToolTip(why + Text::tr("\n\nReview shows exactly these credentials in the vault."));
        setHelpCursor(row);
        auto* titleLabel = new ElidedLabel(title, row);
        titleLabel->setObjectName("recommendationTitle");
        auto* detailLabel = new ElidedLabel(detail, row);
        detailLabel->setObjectName("recommendationText");
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(titleLabel);
        words->addWidget(detailLabel);
        auto* review = new QPushButton(Text::tr("Review"), row);
        review->setObjectName("reviewButton");
        review->setCursor(Qt::PointingHandCursor);
        review->setToolTip(Text::tr("Show them in the vault"));
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(12, 10, 12, 10);
        line->setSpacing(14);
        line->addWidget(iconTile(iconName, 44, 24, row));
        line->addLayout(words, 1);
        line->addWidget(review);
        const QString filter = QString::fromLatin1(core::review_filter(item.kind));
        connect(review, &QPushButton::clicked, this, [this, filter] { emit reviewRequested(filter); });
        rowsLayout_->addWidget(row);
    }
}

void RecommendationsCard::clear() {
    shown_.clear();
    shownState_ = -1;
    while (QLayoutItem* item = rowsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

}  // namespace vault::ui
