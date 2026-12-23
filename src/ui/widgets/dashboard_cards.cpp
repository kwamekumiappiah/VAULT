#include "ui/widgets/dashboard_cards.h"
#include "ui/text.h"

#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QtMath>

#include <algorithm>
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
    return score >= 80 ? QString(Text::tr("Secure")) : score >= 50 ? QString(Text::tr("Fair")) : QString(Text::tr("At risk"));
}
const char* scorePaletteColour(int score) {
    return score >= 80 ? palette::kColorCyan : score >= 50 ? palette::kWarning : palette::kDanger;
}

// The point on a circle at `degrees` (anticlockwise from 3 o'clock, as Qt counts).
QPointF onCircle(const QPointF& centre, qreal radius, qreal degrees) {
    const qreal radians = qDegreesToRadians(degrees);
    return {centre.x() + radius * std::cos(radians), centre.y() - radius * std::sin(radians)};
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
    setMinimumSize(160, 130);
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

    // A 270° gauge, open at the bottom: from 225° (bottom left) clockwise over the top to -45°.
    constexpr qreal kStartDeg = 225;
    constexpr qreal kSweepDeg = 270;
    const qreal pen = 14;
    const qreal glow = 12;  // room for the soft glow around the arc
    const qreal pad = pen / 2 + glow / 2 + 2;
    // The arc's bottom ends sit sin(45°) of the radius below the centre.
    const qreal radius = std::max<qreal>(20, std::min((width() - 2 * pad) / 2, (height() - 2 * pad) / (1 + std::sqrt(0.5))));
    const QPointF centre(width() / 2.0, pad + radius);
    const QRectF arcRect(centre.x() - radius, centre.y() - radius, 2 * radius, 2 * radius);
    const auto qtAngle = [](qreal degrees) { return static_cast<int>(std::lround(degrees * 16)); };

    const bool hasScore = score_.has_value();
    const qreal fraction = hasScore ? std::clamp<qreal>(shown_ / 100.0, 0, 1) : 0;
    const char* colourName = hasScore ? scorePaletteColour(*score_) : palette::kColorPrimary;
    const QColor colour(colourName);

    // A faint pool of blue light inside the gauge, so the middle isn't empty.
    QRadialGradient pool(centre, radius);
    pool.setColorAt(0.0, glass::tint(hasScore ? colourName : palette::kGlowBlue, 0.16));
    pool.setColorAt(0.75, glass::tint(palette::kGlowBlue, 0.05));
    pool.setColorAt(1.0, glass::tint(palette::kGlowBlue, 0.0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(pool);
    painter.drawEllipse(centre, radius, radius);
    painter.setBrush(Qt::NoBrush);

    // The track.
    painter.setPen(QPen(glass::swatch("glass-line"), pen, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(arcRect, qtAngle(kStartDeg), qtAngle(-kSweepDeg));

    // Tick marks inside the arc: the ones up to the score light up as it fills.
    constexpr int kTicks = 36;
    const qreal tickOuter = radius - pen / 2 - 6;
    const qreal tickInner = tickOuter - 6;
    for (int i = 0; i <= kTicks; ++i) {
        const qreal at = static_cast<qreal>(i) / kTicks;
        const qreal degrees = kStartDeg - kSweepDeg * at;
        const bool lit = hasScore && at <= fraction + 1e-6;
        const bool major = i % 9 == 0;
        painter.setPen(QPen(lit ? glass::tint(colourName, major ? 0.95 : 0.7) : glass::swatch("glass-line"),
                            major ? 2.0 : 1.4, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(onCircle(centre, tickOuter, degrees), onCircle(centre, major ? tickInner - 3 : tickInner, degrees));
    }

    if (hasScore && fraction > 0.005) {
        const int span = qtAngle(-kSweepDeg * fraction);
        // A soft glow under the arc.
        painter.setPen(QPen(glass::tint(colourName, 0.18), pen + glow, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(arcRect, qtAngle(kStartDeg), span);
        // The value: blue to cyan along the arc when secure, else its warning colour.
        // (The gradient's seam sits at 270°, in the gap at the bottom.)
        QConicalGradient gradient(centre, 270);
        gradient.setColorAt(0.0, colour);
        gradient.setColorAt(0.125, colour);
        gradient.setColorAt(0.875, QColor(palette::kColorPrimary));
        gradient.setColorAt(1.0, QColor(palette::kColorPrimary));
        painter.setPen(QPen(*score_ >= 80 ? QBrush(gradient) : QBrush(colour), pen, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(arcRect, qtAngle(kStartDeg), span);
        // A bright knob where the value ends.
        const QPointF knob = onCircle(centre, radius, kStartDeg - kSweepDeg * fraction);
        painter.setPen(Qt::NoPen);
        painter.setBrush(glass::tint(colourName, 0.35));
        painter.drawEllipse(knob, pen * 0.85, pen * 0.85);
        painter.setBrush(QColor(palette::kTextPrimary));
        painter.drawEllipse(knob, pen * 0.36, pen * 0.36);
        painter.setBrush(Qt::NoBrush);
    }

    // In the middle: a shield (when there is room), the score in large type, and its word.
    const bool roomy = radius >= 58;
    const QFont numberFont = uiFont(roomy ? type::kTitle : type::kSection);
    const QFont percentFont = uiFont(roomy ? type::kCard : type::kBody);
    const QFont wordFont = uiFont(roomy ? type::kBody : type::kCaption);
    const QFontMetricsF numberMetrics(numberFont);
    const QFontMetricsF percentMetrics(percentFont);
    const qreal numberTop = centre.y() - numberMetrics.height() / 2 + (roomy ? 6 : 0);

    if (roomy) {
        const int iconSize = 22;
        const QPixmap shield = iconPixmap(hasScore && *score_ < 50 ? "shield-exclamation-point" : "shield-check",
                                          hasScore ? colour : QColor(palette::kTextMuted), iconSize);
        painter.drawPixmap(QPointF(centre.x() - iconSize / 2.0, numberTop - iconSize - 2), shield);
    }

    const QString number = hasScore ? QString::number(static_cast<int>(std::lround(shown_))) : QString::fromUtf8("—");
    const QString percent = hasScore ? QString("%") : QString();
    const qreal numberWidth = numberMetrics.horizontalAdvance(number);
    const qreal percentWidth = percentMetrics.horizontalAdvance(percent);
    const qreal left = centre.x() - (numberWidth + percentWidth) / 2;
    const qreal baseline = numberTop + numberMetrics.ascent();
    painter.setPen(QColor(palette::kTextPrimary));
    painter.setFont(numberFont);
    painter.drawText(QPointF(left, baseline), number);
    painter.setPen(QColor(palette::kTextSecondary));
    painter.setFont(percentFont);
    painter.drawText(QPointF(left + numberWidth + 1, baseline), percent);

    QString word;
    QColor wordColour(palette::kTextMuted);
    if (checking_) {
        word = Text::tr("Checking…");
    } else if (hasScore) {
        word = scoreWord(*score_);
        wordColour = colour;
    } else {
        word = Text::tr("No passwords yet");
    }
    painter.setFont(wordFont);
    painter.setPen(wordColour);
    painter.drawText(QRectF(arcRect.left(), numberTop + numberMetrics.height(), arcRect.width(), QFontMetricsF(wordFont).height() + 4),
                     Qt::AlignHCenter | Qt::AlignTop, word);
}

// --- VaultHealthCard ---

VaultHealthCard::VaultHealthCard(QWidget* parent) : QWidget(parent) {
    QHBoxLayout* titleLine = nullptr;
    cardTitle("shield-check", Text::tr("Vault Health"), this, titleLine);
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
    setCheck(encryptedIcon, encryptedText, true, Text::tr("Database encrypted (XChaCha20)"));

    // "No security issues" or "N issues found ›": a button, so it can open the Security page.
    issuesRow_ = new QPushButton(this);
    issuesRow_->setObjectName("healthIssuesRow");  // no hover box: its text lights up instead
    issuesRow_->setCursor(Qt::PointingHandCursor);
    issuesIcon_ = new QLabel(issuesRow_);
    issuesText_ = new ElidedLabel(QString(), issuesRow_);
    issuesText_->setObjectName("healthCheck");
    // A button sizes itself by its own (empty) text, not by the labels inside it: give it exactly
    // the room of one checklist line (its styled text, or the icon if taller), so the words aren't
    // cut and it sits as close to the line above as the other lines do.
    issuesText_->ensurePolished();
    issuesRow_->setFixedHeight(std::max(18, issuesText_->sizeHint().height()));
    auto* issuesLine = new QHBoxLayout(issuesRow_);
    issuesLine->setContentsMargins(0, 0, 0, 0);
    issuesLine->setSpacing(10);
    issuesLine->addWidget(issuesIcon_);
    issuesLine->addWidget(issuesText_, 1);
    checks->addWidget(issuesRow_);
    connect(issuesRow_, &QPushButton::clicked, this, [this] {
        if (issuesRow_->property("link").toBool()) {
            emit issuesRequested();
        }
    });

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
             !state.master ? QString(Text::tr("Master password checked at unlock"))
             : strongMaster ? QString(Text::tr("Strong master password"))
                            : QString(Text::tr("Master password could be stronger")));
    if (!state.master) {
        masterIcon_->setPixmap(iconPixmap("circle-check", QColor(palette::kTextMuted), 18));
    }
    setCheck(lockIcon_, lockText_, state.autoLockMinutes > 0,
             state.autoLockMinutes > 0 ? QString(Text::tr("Auto-lock enabled (%1 min)")).arg(state.autoLockMinutes)
                                       : QString(Text::tr("Auto-lock is off")));
    const bool fine = state.issues == 0;
    if (state.checking && fine) {
        issuesIcon_->setPixmap(iconPixmap("circle-check", QColor(palette::kTextMuted), 18));
        issuesText_->setText(Text::tr("Looking for security issues…"));
    } else {
        setCheck(issuesIcon_, issuesText_, fine,
                 fine ? QString(Text::tr("No security issues"))
                      : Text::tr("%n credential(s) need a look  ›", nullptr, state.issues));
    }
    // Nothing to fix: still enabled, so its tick keeps its colour like the lines above (a disabled
    // button would grey it); it just isn't a link then.
    issuesRow_->setProperty("link", !fine);
    issuesRow_->setCursor(fine ? Qt::ArrowCursor : Qt::PointingHandCursor);
    issuesRow_->setFocusPolicy(fine ? Qt::NoFocus : Qt::TabFocus);
    if (fine && issuesRow_->hasFocus()) {
        issuesRow_->clearFocus();
    }
    // The text's colour hangs on the row's state ("link", hover, focus): Qt works it out again
    // only for the widget that is re-polished, so the text is re-polished too, or it could stay
    // in the link's blue after the last issue is fixed.
    for (QWidget* part : {static_cast<QWidget*>(issuesRow_), static_cast<QWidget*>(issuesText_)}) {
        part->style()->unpolish(part);
        part->style()->polish(part);
        part->update();
    }
    issuesRow_->setToolTip(fine ? QString() : QString(Text::tr("Open the Security page")));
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
    cardTitle("zap", Text::tr("Quick Actions"), this, titleLine);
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
    QPushButton* add = tile("plus", Text::tr("Add Credential"), Text::tr("New credential (Ctrl+N)"));
    QPushButton* generate = tile("zap", Text::tr("Generate"), Text::tr("Open the Password Generator"));
    QPushButton* security = tile("shield", Text::tr("Security"), Text::tr("Weak, reused and old passwords"));
    QPushButton* lock = tile("lock", Text::tr("Lock Vault"), Text::tr("Lock now (Ctrl+L)"));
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
    cardTitle("chart-column", Text::tr("Insights"), this, titleLine);
    auto* more = new QPushButton(icon("chevron-right", QColor(palette::kTextSecondary), 18), QString(), this);
    more->setObjectName("cardArrow");
    more->setCursor(Qt::PointingHandCursor);
    more->setToolTip(Text::tr("Open the Security Center"));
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
        const char* filter;  // the search that lists them (core::review_filter)
        const char* iconName;
        QString text;
    };
    std::vector<Line> lines;
    const int weak = static_cast<int>(report.weak.size());
    if (weak > 0) {
        lines.push_back({core::review_filter(core::Recommendation::StrengthenWeak), "shield-exclamation-point",
                         Text::tr("%n weak password(s)", nullptr, weak)});
    }
    const int reused = report.reused_count();
    if (reused > 0) {
        lines.push_back({core::review_filter(core::Recommendation::UpdateReused), "copy",
                         QString(Text::tr("%1 reused passwords")).arg(reused)});
    }
    const int old = static_cast<int>(report.old.size());
    if (old > 0) {
        lines.push_back({core::review_filter(core::Recommendation::ChangeOld), "clock",
                         QString(Text::tr("%1 not changed in over a year")).arg(old)});
    }
    const int none = static_cast<int>(report.no_password.size());
    if (none > 0) {
        lines.push_back({core::review_filter(core::Recommendation::AddPasswords), "key-round",
                         QString(Text::tr("%1 without a password")).arg(none)});
    }

    if (lines.empty()) {
        // As in the reference: a calm, blue-edged note.
        auto* note = new QFrame(rows_);
        note->setObjectName("insightsFine");
        auto* icon = new QLabel(note);
        icon->setPixmap(iconPixmap(checking ? "hourglass" : "circle-check", QColor(palette::kColorPrimary), 26));
        auto* title = new QLabel(checking ? Text::tr("Checking your passwords…")
                                          : report.with_password + static_cast<int>(report.no_password.size()) == 0
                                              ? QString(Text::tr("Nothing to check yet"))
                                              : QString(Text::tr("Your vault is in great shape!")),
                                 note);
        title->setObjectName("insightsFineTitle");
        auto* text = new QLabel(checking ? QString(Text::tr("Insights appear in a moment."))
                                         : report.with_password + static_cast<int>(report.no_password.size()) == 0
                                             ? QString(Text::tr("Add a credential to see insights."))
                                             : QString(Text::tr("No actions needed.")),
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
        row->setToolTip(Text::tr("Show them in the vault"));
        const QString filter = QString::fromLatin1(line.filter);
        connect(row, &QPushButton::clicked, this, [this, filter] { emit reviewRequested(filter); });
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
