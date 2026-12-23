#pragma once

#include <QString>
#include <QWidget>
#include <cstdint>
#include <utility>
#include <vector>

#include "core/vault_audit.h"

class QLabel;
class QPushButton;
class QVBoxLayout;
class QVariantAnimation;

namespace vault::ui {

// A bar that fills to a password's strength, in its colour (the Security tab).
class StrengthMeter : public QWidget {
public:
    explicit StrengthMeter(QWidget* parent = nullptr);
    // `fraction` 0..1; `animate`: fills up from empty (motion::kNormal).
    void setLevel(qreal fraction, const QColor& colour, bool animate);
    QSize sizeHint() const override { return {160, 8}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    qreal target_ = 0;
    qreal shown_ = 0;
    QColor colour_;
    QVariantAnimation* fill_ = nullptr;
};

// The detail card's Security tab (D1): what VAULT knows about one credential's password and
// website (core::credential_security), and what to do about it. Never the password itself.
class SecurityTab : public QWidget {
    Q_OBJECT

public:
    explicit SecurityTab(QWidget* parent = nullptr);

    // `reusedWith`: the other credentials with the same password (id, title), in the list's order.
    // `checking`: the strength isn't known yet because the check is still running.
    // `animate`: a newly chosen credential (the strength bar fills up).
    void showSecurity(const core::CredentialSecurity& security,
                      const std::vector<std::pair<std::int64_t, QString>>& reusedWith, bool checking, bool animate);
    void clear();

signals:
    void openCredentialRequested(std::int64_t id);  // a credential named under Reuse
    void changePasswordRequested();                 // opens the editor

private:
    QLabel* strengthWord_ = nullptr;
    StrengthMeter* meter_ = nullptr;
    QLabel* strengthHint_ = nullptr;
    QLabel* reuseText_ = nullptr;
    QWidget* reuseList_ = nullptr;
    QVBoxLayout* reuseLayout_ = nullptr;
    QLabel* ageText_ = nullptr;
    QLabel* ageHint_ = nullptr;
    QLabel* siteText_ = nullptr;
    QLabel* todoText_ = nullptr;
    QLabel* todoIcon_ = nullptr;
    QPushButton* changePassword_ = nullptr;
};

// Sets a label's colour by meaning (stylesheet QLabel[tone=...]): "good", "warn", "bad" or "" (plain).
void setTone(QLabel* label, const char* tone);

}  // namespace vault::ui
