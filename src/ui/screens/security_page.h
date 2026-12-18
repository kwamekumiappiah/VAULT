#pragma once

#include <QWidget>

#include <vector>

#include "core/entry.h"
#include "core/vault_audit.h"
#include "ui/widgets/dashboard_cards.h"

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace vault::ui {

// The Security page (R4): every credential that needs a look, in four sections (weak, reused,
// old, no password), each with Open (shows it in the vault) and Change password (opens its
// editor). It only shows the audit's results: no password is ever on this page.
class SecurityPage : public QWidget {
    Q_OBJECT

public:
    explicit SecurityPage(QWidget* parent = nullptr);

    void setData(const std::vector<core::Entry>& entries, const core::AuditReport& report, bool checking,
                 std::int64_t now);
    void showSection(SecuritySection section);  // scrolls to it
    void clear();                               // on lock: no titles left behind

signals:
    void openRequested(qlonglong id);
    void changeRequested(qlonglong id);

private:
    QWidget* addSection(SecuritySection section, const QString& iconName, const QString& title,
                        const QString& why, int count);
    QWidget* addRow(QVBoxLayout* into, const core::Entry& entry, const QString& detail, bool addPassword);

    QScrollArea* scroll_ = nullptr;
    QWidget* body_ = nullptr;
    QVBoxLayout* sections_ = nullptr;
    QLabel* summary_ = nullptr;
    std::vector<std::pair<SecuritySection, QWidget*>> anchors_;
};

}  // namespace vault::ui
