#pragma once

#include <QWidget>

#include <optional>

#include "core/password_generator.h"
#include "core/vault_audit.h"

class QLabel;
class QPushButton;
class QVBoxLayout;
class QVariantAnimation;

namespace vault::ui {

// The sections of the Security page; Insights rows open one of them.
enum class SecuritySection { Weak, Reused, Old, NoPassword };

// The ring on the Vault Health card: a gauge from 0 to 100 with the score in the middle.
// It fills up from 0 when the score first appears, and slides when the score changes.
class HealthRing : public QWidget {
    Q_OBJECT

public:
    explicit HealthRing(QWidget* parent = nullptr);
    void setScore(std::optional<int> score, bool checking);
    void clear();
    QSize sizeHint() const override { return {170, 110}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::optional<int> score_;
    bool checking_ = false;
    qreal shown_ = 0;  // the value drawn (animates towards score_)
    QVariantAnimation* fill_ = nullptr;
};

// What the Vault Health card shows. Nothing here is secret: levels, counts and settings.
struct HealthState {
    std::optional<int> score;
    bool checking = false;                     // passwords still being looked at
    int issues = 0;
    std::optional<core::Strength> master;      // scored at unlock; empty if not known
    int autoLockMinutes = 0;                   // 0 = never
};

class VaultHealthCard : public QWidget {
    Q_OBJECT

public:
    explicit VaultHealthCard(QWidget* parent = nullptr);
    void setState(const HealthState& state);
    void clear();

signals:
    void issuesRequested();  // the "N issues" line: open the Security page

private:
    HealthRing* ring_ = nullptr;
    QLabel* masterIcon_ = nullptr;
    QLabel* masterText_ = nullptr;
    QLabel* lockIcon_ = nullptr;
    QLabel* lockText_ = nullptr;
    QPushButton* issuesRow_ = nullptr;
    QLabel* issuesIcon_ = nullptr;
    QLabel* issuesText_ = nullptr;
};

class QuickActionsCard : public QWidget {
    Q_OBJECT

public:
    explicit QuickActionsCard(QWidget* parent = nullptr);

signals:
    void addRequested();
    void generateRequested();
    void securityRequested();
    void lockRequested();
};

class InsightsCard : public QWidget {
    Q_OBJECT

public:
    explicit InsightsCard(QWidget* parent = nullptr);
    void setReport(const core::AuditReport& report, bool checking);
    void clear();

signals:
    void sectionRequested(vault::ui::SecuritySection section);
    void securityRequested();  // the › in the title

private:
    QWidget* rows_ = nullptr;
    QVBoxLayout* rowsLayout_ = nullptr;
};

}  // namespace vault::ui
