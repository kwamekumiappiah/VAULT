#pragma once

#include <QList>
#include <QWidget>

#include "ui/widgets/security_cards.h"

class QScrollArea;

namespace vault::ui {

// The Security Center (R5, docs/design/reference/security.png), shown in place of the vault's
// columns: five tiles (Vault Health, Total Items, Weak Passwords, Reused Passwords, Missing
// Website), then Security Score, Security Checks and Quick Actions, then the Password Security
// Overview chart and the Security Recommendations. It only shows the audit's results: levels,
// counts and settings. No password, and no credential's title, is ever on this page.
class SecurityPage : public QWidget {
    Q_OBJECT

public:
    explicit SecurityPage(QWidget* parent = nullptr);

    void setState(const SecurityState& state);
    void clear();  // on lock: no numbers left behind
    QList<QWidget*> glassPanels() const { return panels_; }

signals:
    void reviewRequested(const QString& filter);  // list these credentials, e.g. "is:weak"
    void changeMasterRequested();
    void generatorRequested();
    void settingsRequested();
    void recoveryKeyRequested();  // Set Up / Replace Recovery Key

private:
    QScrollArea* scroll_ = nullptr;
    SecurityStatTile* health_ = nullptr;
    SecurityStatTile* total_ = nullptr;
    SecurityStatTile* weak_ = nullptr;
    SecurityStatTile* reused_ = nullptr;
    SecurityStatTile* noWebsite_ = nullptr;
    SecurityScoreCard* score_ = nullptr;
    SecurityChecksCard* checks_ = nullptr;
    SecurityActionsCard* actions_ = nullptr;
    OverviewCard* overview_ = nullptr;
    RecommendationsCard* recommendations_ = nullptr;
    QList<QWidget*> panels_;
};

}  // namespace vault::ui
