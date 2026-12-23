#include "ui/screens/security_page.h"
#include "ui/text.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

#include "ui/glass.h"
#include "ui/layout_metrics.h"

namespace vault::ui {

namespace {

QString healthWord(core::HealthLevel level) {
    switch (level) {
    case core::HealthLevel::Excellent: return Text::tr("Excellent");
    case core::HealthLevel::Good:      return Text::tr("Good");
    case core::HealthLevel::Fair:      return Text::tr("Fair");
    case core::HealthLevel::AtRisk:    return Text::tr("At risk");
    }
    return "";
}

const char* healthTone(core::HealthLevel level) {
    switch (level) {
    case core::HealthLevel::Excellent: return "success";
    case core::HealthLevel::Good:      return "info";
    case core::HealthLevel::Fair:      return "warning";
    case core::HealthLevel::AtRisk:    return "danger";
    }
    return "plain";
}

// A count's colour: green when there is nothing to fix, else `problem`.
const char* countTone(int count, const char* problem) {
    return count == 0 ? "success" : problem;
}

}  // namespace

SecurityPage::SecurityPage(QWidget* parent) : QWidget(parent) {
    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("securityScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* body = new QWidget;
    body->setObjectName("securityBody");
    scroll_->setWidget(body);

    // Each card is a glass panel holding one of the widgets.
    auto glassCard = [this, body](QWidget* content) {
        auto* card = new QFrame(body);
        card->setObjectName("card");
        makeGlass(card);
        auto* inside = new QVBoxLayout(card);
        inside->setContentsMargins(0, 0, 0, 0);
        content->setParent(card);
        inside->addWidget(content);
        panels_.append(card);
        return card;
    };

    health_ = new SecurityStatTile("shield-check", Text::tr("Vault Health"));
    health_->setInfo(Text::tr("Your Security Score in a word. Excellent: 90 or more. Good: 75 to 89.\n"
                     "Fair: 50 to 74. At risk: below 50."));
    total_ = new SecurityStatTile("key", Text::tr("Total Items"));
    total_->setToolTip(Text::tr("Every credential in your vault."));
    weak_ = new SecurityStatTile("triangle-exclamation-point", Text::tr("Weak Passwords"));
    weak_->setToolTip(Text::tr("Passwords that are easy to guess: short, very common, or built from obvious patterns."));
    reused_ = new SecurityStatTile("copy", Text::tr("Reused Passwords"));
    reused_->setToolTip(Text::tr("Credentials that share their password with another one. One leak opens all of them."));
    noWebsite_ = new SecurityStatTile("link", Text::tr("Missing Website"));
    noWebsite_->setToolTip(Text::tr("Credentials without a website saved. Not a risk, but VAULT can't open the site for you."));
    auto* tiles = new QHBoxLayout;
    tiles->setSpacing(layout::kGap);
    for (SecurityStatTile* tile : {health_, total_, weak_, reused_, noWebsite_}) {
        QFrame* card = glassCard(tile);
        card->setFixedHeight(96);
        tiles->addWidget(card, 1);
    }

    score_ = new SecurityScoreCard;
    checks_ = new SecurityChecksCard;
    actions_ = new SecurityActionsCard;
    auto* middle = new QHBoxLayout;
    middle->setSpacing(layout::kGap);
    middle->addWidget(glassCard(score_), 4);
    middle->addWidget(glassCard(checks_), 6);
    middle->addWidget(glassCard(actions_), 4);

    overview_ = new OverviewCard;
    recommendations_ = new RecommendationsCard;
    auto* bottom = new QHBoxLayout;
    bottom->setSpacing(layout::kGap);
    bottom->addWidget(glassCard(overview_), 5);
    bottom->addWidget(glassCard(recommendations_), 7);

    auto* rows = new QVBoxLayout(body);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(layout::kGap);
    rows->addLayout(tiles);
    rows->addLayout(middle, 5);
    rows->addLayout(bottom, 4);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll_);

    connect(recommendations_, &RecommendationsCard::reviewRequested, this, &SecurityPage::reviewRequested);
    connect(actions_, &SecurityActionsCard::reviewRequested, this, &SecurityPage::reviewRequested);
    connect(actions_, &SecurityActionsCard::changeMasterRequested, this, &SecurityPage::changeMasterRequested);
    connect(actions_, &SecurityActionsCard::generatorRequested, this, &SecurityPage::generatorRequested);
    connect(actions_, &SecurityActionsCard::recoveryKeyRequested, this, &SecurityPage::recoveryKeyRequested);
    connect(checks_, &SecurityChecksCard::settingsRequested, this, &SecurityPage::settingsRequested);
    clear();
}

void SecurityPage::setState(const SecurityState& state) {
    const core::AuditReport& report = state.report;
    const bool checking = report.checking();

    if (report.score) {
        const core::HealthLevel level = core::health_level(*report.score);
        health_->setValue(healthWord(level), healthTone(level));
    } else {
        health_->setValue(checking ? Text::tr("Checking…") : QString::fromUtf8("—"), "muted");
    }
    total_->setValue(QString::number(report.total), "plain");
    // Weak and reused are only known once checked; until then the count can only grow.
    const int weak = static_cast<int>(report.weak.size());
    weak_->setValue(QString::number(weak), checking && weak == 0 ? "muted" : countTone(weak, "danger"));
    const int reused = report.reused_count();
    reused_->setValue(QString::number(reused), checking && reused == 0 ? "muted" : countTone(reused, "warning"));
    const int noWebsite = static_cast<int>(report.no_website.size());
    noWebsite_->setValue(QString::number(noWebsite), countTone(noWebsite, "warning"));

    score_->setState(state);
    checks_->setState(state);
    actions_->setState(state);
    overview_->setState(state);
    recommendations_->setState(state);
}

void SecurityPage::clear() {
    for (SecurityStatTile* tile : {health_, total_, weak_, reused_, noWebsite_}) {
        tile->setValue(QString(), "plain");
    }
    score_->clear();
    checks_->clear();
    actions_->clear();
    overview_->clear();
    recommendations_->clear();
}

}  // namespace vault::ui
