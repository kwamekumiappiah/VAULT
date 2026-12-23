#pragma once

#include <QFrame>
#include <QWidget>

#include <array>
#include <optional>
#include <vector>

#include "core/password_generator.h"
#include "core/vault_audit.h"

class QLabel;
class QPushButton;
class QVBoxLayout;
class QVariantAnimation;

namespace vault::ui {

class HealthRing;

// The cards of the Security Center (R5, docs/design/reference/security.png). They only show what
// core/vault_audit.h worked out: levels, counts and settings. No password, no fingerprint, no title.

// One of the five tiles across the top: an icon in a rounded square, a label, and a big value.
class SecurityStatTile : public QWidget {
    Q_OBJECT

public:
    SecurityStatTile(const QString& iconName, const QString& label, QWidget* parent = nullptr);
    // `tone`: "plain", "success", "warning", "danger", "info" or "muted" (theme.cpp colours it).
    void setValue(const QString& text, const char* tone);
    void setInfo(const QString& tip);  // shows an (i) at the top right with this tooltip

private:
    QLabel* value_ = nullptr;
    QLabel* info_ = nullptr;
};

// Everything the Security Center shows, gathered by VaultScreen.
struct SecurityState {
    core::AuditReport report;
    std::optional<core::Strength> master;  // scored at unlock; empty if not known
    int autoLockMinutes = 0;               // 0 = off
    bool recoveryKey = false;              // a recovery key is set up (R6)
    std::int64_t lastBackupAt = 0;         // B1: Unix seconds, 0 = never
};

// The Security Score card: the gauge (R4's HealthRing) and a sentence about it.
class SecurityScoreCard : public QWidget {
    Q_OBJECT

public:
    explicit SecurityScoreCard(QWidget* parent = nullptr);
    void setState(const SecurityState& state);
    void clear();

private:
    HealthRing* ring_ = nullptr;
    QLabel* text_ = nullptr;
};

// The Security Checks card: master password, encryption, auto-lock, uniqueness, data integrity.
class SecurityChecksCard : public QWidget {
    Q_OBJECT

public:
    explicit SecurityChecksCard(QWidget* parent = nullptr);
    void setState(const SecurityState& state);
    void clear();

signals:
    void settingsRequested();  // the Security settings link in the title line

private:
    struct Row {
        QLabel* name = nullptr;
        QWidget* status = nullptr;  // icon + word; cross-fades when it changes
        QLabel* statusIcon = nullptr;
        QLabel* statusText = nullptr;
        QString shown;              // what it shows now (to see a change)
    };
    void setRow(Row& row, core::CheckState state, const QString& word);
    std::array<Row, 7> rows_;
};

// Quick Actions: Fix Top Issue, Change Master Password, Password Generator, and Set Up (or Replace)
// Recovery Key. Security Settings is a link on the checks card.
class SecurityActionsCard : public QWidget {
    Q_OBJECT

public:
    explicit SecurityActionsCard(QWidget* parent = nullptr);
    // Fix Top Issue reviews the most important recommendation; greyed out when there is none.
    void setState(const SecurityState& state);
    void clear();

signals:
    void reviewRequested(const QString& filter);  // Fix Top Issue: e.g. "is:reused"
    void changeMasterRequested();
    void generatorRequested();
    void recoveryKeyRequested();  // set up, or replace, the recovery key

private:
    QPushButton* fix_ = nullptr;
    QPushButton* recovery_ = nullptr;
    QString fixFilter_;  // the search Fix Top Issue runs; empty = nothing to fix
};

// The ring chart of the Password Security Overview. Every credential is counted once
// (core::password_buckets). The segments sweep round when it first has data, and slide to new
// sizes when the counts change.
class OverviewRing : public QWidget {
    Q_OBJECT

public:
    static constexpr int kParts = 7;  // strong, fair, weak, reused, no password, unreadable, unchecked
    using Values = std::array<qreal, kParts>;

    explicit OverviewRing(QWidget* parent = nullptr);
    void setBuckets(const core::PasswordBuckets& buckets);
    void clear();
    QSize sizeHint() const override { return {170, 170}; }
    static QColor partColour(int part);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Values target_{};
    Values from_{};
    Values shown_{};
    int total_ = 0;
    bool hasData_ = false;
    QVariantAnimation* move_ = nullptr;
};

class OverviewCard : public QWidget {
    Q_OBJECT

public:
    explicit OverviewCard(QWidget* parent = nullptr);
    void setState(const SecurityState& state);
    void clear();

private:
    OverviewRing* ring_ = nullptr;
    QVBoxLayout* legend_ = nullptr;
    QWidget* legendHost_ = nullptr;
};

// Security Recommendations: one row per problem found, most important first, each with Review.
class RecommendationsCard : public QWidget {
    Q_OBJECT

public:
    explicit RecommendationsCard(QWidget* parent = nullptr);
    void setState(const SecurityState& state);
    void clear();

signals:
    // Review: list exactly the credentials it is about (the text is a search, e.g. "is:reused").
    void reviewRequested(const QString& filter);

private:
    QWidget* rows_ = nullptr;
    QVBoxLayout* rowsLayout_ = nullptr;
    std::vector<core::RecommendationItem> shown_;
    int shownState_ = -1;  // what the empty note said (-1: rows shown)
};

}  // namespace vault::ui
