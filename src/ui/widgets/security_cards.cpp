#include "ui/widgets/security_cards.h"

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

QString plural(int count, const char* one, const char* many) {
    return QString("%1 %2").arg(count).arg(count == 1 ? one : many);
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
    QHBoxLayout* title = titleLine("shield-check", "Security Score", this);
    title->addWidget(infoMark("The share of checked passwords that are Good or better and not used anywhere else.\n"
                              "VAULT checks them on this PC only, one at a time: nothing is sent anywhere,\n"
                              "and no password is kept after it is checked.",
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
        text = QString::fromUtf8("Checking your passwords on this PC…\n%1 of %2 done.")
                   .arg(report.checked + static_cast<int>(report.unreadable.size()))
                   .arg(report.with_password);
    } else if (!report.score) {
        text = report.total == 0 ? QString("Add a credential to see your score.")
                                 : QString("Add passwords to your credentials\nto see your score.");
    } else {
        const bool nothingToDo = core::recommendations(report).empty();
        switch (core::health_level(*report.score)) {
        case core::HealthLevel::Excellent:
            text = nothingToDo ? QString("Your vault is in great shape!\nNothing needs doing right now.")
                               : QString("Your vault is in great shape!\nOnly a few minor improvements\nare recommended.");
            break;
        case core::HealthLevel::Good:
            text = QString("Your vault is in good shape.\nA few passwords could be safer.");
            break;
        case core::HealthLevel::Fair:
            text = QString("Some passwords need attention.\nStart with the recommendations below.");
            break;
        case core::HealthLevel::AtRisk:
            text = QString("Many passwords are weak or reused.\nFix the top recommendations first.");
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
    QHBoxLayout* title = titleLine("shield-check", "Security Checks", this);
    title->addWidget(infoMark("How VAULT itself is protected and set up (not your individual passwords).\n"
                              "Green: fine. Amber: could be better. Red: something is wrong.\n"
                              "Point at any row for details.",
                              this));
    title->addStretch();
    auto* settingsLink = new QPushButton("Security settings", this);
    settingsLink->setObjectName("securityLink");
    settingsLink->setCursor(Qt::PointingHandCursor);
    settingsLink->setToolTip("Auto-lock, clipboard clearing, how long a shown password stays visible, privacy and "
                             "the recovery key.");
    connect(settingsLink, &QPushButton::clicked, this, &SecurityChecksCard::settingsRequested);
    title->addWidget(settingsLink);
    layout->addLayout(title);
    layout->addSpacing(10);

    const char* const icons[] = {"lock-keyhole", "shield-keyhole", "lock", "fingerprint-pattern", "database",
                                 "life-buoy", "hard-drive"};
    const char* const tips[] = {
        "The password that opens VAULT. It was scored as you unlocked; only the level is kept, never the password.\n"
        "Green: Strong or better. Amber: it could be guessed more easily; use Change Master Password.",
        "Every credential in your vault file is encrypted with XChaCha20-Poly1305, using a key made from your\n"
        "master password. Without that password the file is unreadable. This is always on.",
        "VAULT locks itself after a while without use, so nobody can open your vault if you leave your PC.\n"
        "Amber: auto-lock is off. Turn it on in Security Settings.",
        "Whether two or more credentials share the same password. If one site leaks it, every account using it\n"
        "is open. Amber: some passwords are reused; Review them under Security Recommendations.",
        "Whether every stored password still decrypts correctly. The encryption also works as a seal: if even one\n"
        "byte is damaged (a failing disk, a bad copy, tampering), it fails instead of giving a wrong password.\n"
        "Red: some passwords could not be decrypted; restore them from a backup or set new ones.",
        "A long code, shown once, that opens your vault if you ever forget the master password. Without it, a\n"
        "forgotten master password means the vault can't be opened by anyone, you included.\n"
        "Amber: none is set up yet. Use Set Up Recovery Key, then keep the code somewhere safe, away from this PC.",
        "A copy of your vault kept away from this PC (a USB stick, another disk), in case the disk fails or the file\n"
        "is lost. It stays encrypted and opens with the master password the vault had when it was made.\n"
        "Amber: no backup in the last 30 days. Use Settings → Data & Maintenance → Backup Vault.",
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

    rows_[0].name->setText("Master password strength");
    setRow(rows_[0], checks.master,
           checks.master == core::CheckState::Pending ? QString("Not known")
           : checks.master == core::CheckState::Pass  ? (*state.master >= core::Strength::VeryStrong ? QString("Very strong")
                                                                                                   : QString("Strong"))
                                                      : QString("Could be stronger"));

    rows_[1].name->setText("Database encryption (XChaCha20)");
    setRow(rows_[1], checks.encryption, "Enabled");

    rows_[2].name->setText(state.autoLockMinutes > 0 ? QString("Auto-lock (%1 min)").arg(state.autoLockMinutes)
                                                     : QString("Auto-lock"));
    setRow(rows_[2], checks.auto_lock, checks.auto_lock == core::CheckState::Pass ? QString("Enabled") : QString("Off"));

    rows_[3].name->setText("Password uniqueness");
    const int reused = state.report.reused_count();
    setRow(rows_[3], checks.uniqueness,
           checks.uniqueness == core::CheckState::Pass   ? QString("No duplicates")
           : checks.uniqueness == core::CheckState::Warn ? QString("%1 reused").arg(reused)
                                                         : QString::fromUtf8("Checking…"));

    rows_[4].name->setText("Data integrity");
    const int unreadable = static_cast<int>(state.report.unreadable.size());
    setRow(rows_[4], checks.integrity,
           checks.integrity == core::CheckState::Pass ? QString("Verified") : QString("%1 unreadable").arg(unreadable));
    rows_[4].status->setToolTip(unreadable > 0 ? QString("%1 could not be decrypted. Restore them from a backup or "
                                                         "set a new password.")
                                                     .arg(plural(unreadable, "password", "passwords"))
                                               : QString());

    rows_[5].name->setText("Recovery key");
    setRow(rows_[5], checks.recovery,
           checks.recovery == core::CheckState::Pass ? QString("Set up") : QString("Not set up"));

    rows_[6].name->setText("Backup");
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    setRow(rows_[6], core::backup_check(state.lastBackupAt, now),
           state.lastBackupAt > 0 ? QString::fromStdString(core::time_ago(state.lastBackupAt, now))
                                  : QString("None yet"));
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
    layout->addLayout(titleLine("zap", "Quick Actions", this));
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
    fix_ = add("wrench", "Fix Top Issue", QString(), true);
    QPushButton* master = add("key-round", "Change Master Password",
                              "Change the password that opens VAULT. Your credentials stay as they are.", false);
    QPushButton* generator = add("dices", "Password Generator", "Make a strong, random new password.", false);
    recovery_ = add("life-buoy", "Set Up Recovery Key", QString(), false);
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
    button->setText(hasKey ? QString("Replace Recovery Key") : QString("Set Up Recovery Key"));
    button->setToolTip(hasKey ? QString("Make a new recovery key. The old code stops working at once.")
                              : QString("A long code, shown once, that opens your vault if you forget the master "
                                        "password."));
}
}  // namespace

void SecurityActionsCard::setState(const SecurityState& state) {
    showRecoveryAction(recovery_, state.recoveryKey);
    const std::vector<core::RecommendationItem> items = core::recommendations(state.report);
    if (items.empty()) {
        fixFilter_.clear();
        const bool checking = state.report.checking();
        fix_->setText(checking ? QString::fromUtf8("Checking…") : QString("Nothing to Fix"));
        fix_->setToolTip(checking ? QString("Your passwords are still being checked.")
                                  : QString("No recommendations right now. Well done."));
        fix_->setEnabled(false);
        return;
    }
    // The first recommendation is the most important one (core::recommendations).
    const core::RecommendationItem& top = items.front();
    fixFilter_ = QString::fromLatin1(core::review_filter(top.kind));
    QString what;
    switch (top.kind) {
    case core::Recommendation::UpdateReused:   what = "the reused passwords"; break;
    case core::Recommendation::StrengthenWeak: what = "the weak passwords"; break;
    case core::Recommendation::ImproveFair:    what = "the fair passwords"; break;
    case core::Recommendation::ChangeOld:      what = "the passwords not changed in over a year"; break;
    case core::Recommendation::AddPasswords:   what = "the credentials without a password"; break;
    case core::Recommendation::AddWebsites:    what = "the credentials without a website"; break;
    }
    fix_->setText("Fix Top Issue");
    fix_->setToolTip(QString("Show %1 in the vault (%2 in all): the most important thing to fix right now.")
                         .arg(what).arg(top.count));
    fix_->setEnabled(true);
}

void SecurityActionsCard::clear() {
    showRecoveryAction(recovery_, false);
    fixFilter_.clear();
    fix_->setText("Fix Top Issue");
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
                     total_ == 1 ? QString("Item") : QString("Items"));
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
    QHBoxLayout* title = titleLine("chart-pie", "Password Security Overview", this);
    title->addWidget(infoMark("Every credential, counted once, by how safe its password is.\n"
                              "VAULT rates a password by its length and variety, and by the patterns attackers\n"
                              "try first: common passwords, words, keyboard runs (qwerty), sequences (1234),\n"
                              "repeats, dates and the site's own name. Reused comes first, whatever the strength.\n"
                              "Point at any row for details.",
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
        const char* name;
        int count;
        bool always;      // shown even at 0 (the four of the design)
        const char* tip;  // what it means, for people new to this
    };
    const Part parts[] = {
        {0, "Strong", buckets.strong, true,
         "Rated Good or better, and not used for any other credential. Nothing to do."},
        {1, "Fair", buckets.fair, true,
         "Not terrible, but could be guessed with some effort, e.g. a word plus a year like \"Summer2024!\".\n"
         "Worth upgrading when you have time."},
        {2, "Weak", buckets.weak, true,
         "Easy to guess: short, very common, or built from obvious patterns, e.g. \"password1\".\n"
         "Change these first after any reused ones."},
        {3, "Reused", buckets.reused, true,
         "The same password as another credential, however strong it is. If one site leaks it, every\n"
         "account using it is open. Give each one its own password."},
        {4, "No password", buckets.no_password, false,
         "No password saved. Fine for a note or a site you sign in to by email link."},
        {5, "Unreadable", buckets.unreadable, false,
         "A password that could not be decrypted: the data is damaged (see Data integrity)."},
        {6, "Checking", buckets.unchecked, false,
         "Not looked at yet. Passwords are checked on this PC, one at a time, right after unlocking or a change."},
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
        const QString label = part.index == 6 ? QString::fromUtf8("Checking… (%1)").arg(part.count)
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
    QHBoxLayout* title = titleLine("lightbulb", "Security Recommendations", this);
    title->addWidget(infoMark("What to fix, most important first. Review shows exactly those credentials in the vault:\n"
                              "fix each one and the recommendation shrinks or goes away.\n"
                              "Point at any row for details.",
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
        auto* title = new QLabel(checking            ? QString::fromUtf8("Checking your passwords…")
                                 : report.total == 0 ? QString("Nothing to check yet")
                                                     : QString("Nothing to fix right now"),
                                 note);
        title->setObjectName("insightsFineTitle");
        auto* text = new QLabel(checking            ? QString("Recommendations appear in a moment.")
                                : report.total == 0 ? QString("Add a credential to see recommendations.")
                                                    : QString("Every password is strong, unique and up to date."),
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
            title = "Update reused passwords";
            detail = QString("You have %1 used across multiple accounts.").arg(plural(n, "password", "passwords"));
            why = "If one site leaks a password you use elsewhere, attackers try it on your other accounts too.\nGive each credential its own password (the Password Generator makes one in a click).";
            break;
        case core::Recommendation::StrengthenWeak:
            iconName = "shield-exclamation-point";
            title = "Strengthen weak passwords";
            detail = QString("%1 easy to guess.").arg(n == 1 ? QString("1 password is") : QString("%1 passwords are").arg(n));
            why = "Short, common or patterned passwords are the first ones attackers try. Replace them with long,\nrandom ones.";
            break;
        case core::Recommendation::ImproveFair:
            iconName = "shield-half";
            title = "Improve fair passwords";
            detail = QString("%1 be stronger.").arg(n == 1 ? QString("1 password could") : QString("%1 passwords could").arg(n));
            why = "Not weak, but guessable with some effort. Upgrade them when you have a moment.";
            break;
        case core::Recommendation::ChangeOld:
            iconName = "clock";
            title = "Change old passwords";
            detail = QString("%1 changed in over a year.")
                         .arg(n == 1 ? QString("1 password hasn't been") : QString("%1 passwords haven't been").arg(n));
            why = "A password that leaked without anyone noticing keeps working until it is changed. Changing\nolder ones limits that.";
            break;
        case core::Recommendation::AddPasswords:
            iconName = "key-round";
            title = "Add missing passwords";
            detail = QString("%1 no password.").arg(n == 1 ? QString("1 item has") : QString("%1 items have").arg(n));
            why = "Maybe the password was never saved. Fine for notes or sites you sign in to by email link.";
            break;
        case core::Recommendation::AddWebsites:
            iconName = "link";
            title = "Add missing website information";
            detail = QString("%1 missing a website URL.").arg(n == 1 ? QString("1 item is") : QString("%1 items are").arg(n));
            why = "Not a security risk: with the website saved, VAULT can open the site for you and you can tell\nsimilar logins apart.";
            break;
        }
        auto* row = new QFrame(rows_);
        row->setObjectName("recommendationRow");
        row->setToolTip(why + "\n\nReview shows exactly these credentials in the vault.");
        setHelpCursor(row);
        auto* titleLabel = new ElidedLabel(title, row);
        titleLabel->setObjectName("recommendationTitle");
        auto* detailLabel = new ElidedLabel(detail, row);
        detailLabel->setObjectName("recommendationText");
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(titleLabel);
        words->addWidget(detailLabel);
        auto* review = new QPushButton("Review", row);
        review->setObjectName("reviewButton");
        review->setCursor(Qt::PointingHandCursor);
        review->setToolTip("Show them in the vault");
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
