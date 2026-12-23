#pragma once

#include <QString>
#include <QWidget>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/history.h"

class QLabel;
class QPushButton;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace vault::ui {

// The detail card's Activity tab (D1): when the credential was created, changed and used; its
// timeline (core/history.h: what happened, never a value); and its previous passwords, masked
// until revealed (each decrypted only when asked, like the current one).
class ActivityTab : public QWidget {
    Q_OBJECT

public:
    explicit ActivityTab(QWidget* parent = nullptr);

    struct Times {
        std::int64_t created = 0;
        std::int64_t updated = 0;
        std::int64_t used = 0;
    };
    // `oldPasswordDates`: when each kept previous password was replaced, newest first.
    // `keepsOldPasswords`: Settings keeps them. `animate`: a newly chosen credential (the
    // timeline fades in). Any revealed previous password is hidden again.
    void showActivity(const Times& times, const std::vector<core::history::Event>& events,
                      const std::vector<std::int64_t>& oldPasswordDates, bool keepsOldPasswords, bool animate);
    void clear();

    // Shows previous password `index` (as listed) for the reveal time, then hides it again.
    void revealOldPassword(std::size_t index, const QString& password);
    void hideOldPasswords();
    void setRevealSeconds(int seconds);  // 0 = until hidden by hand

signals:
    void revealOldPasswordRequested(std::size_t index);
    void copyOldPasswordRequested(std::size_t index);
    void clearHistoryRequested();

private:
    QLabel* created_ = nullptr;
    QLabel* updated_ = nullptr;
    QLabel* used_ = nullptr;
    QWidget* timeline_ = nullptr;
    QVBoxLayout* timelineLayout_ = nullptr;
    QWidget* oldCard_ = nullptr;
    QVBoxLayout* oldLayout_ = nullptr;
    QLabel* oldNote_ = nullptr;
    QPushButton* clearHistory_ = nullptr;
    std::vector<QLabel*> oldValues_;        // the masked or revealed previous passwords
    std::vector<QToolButton*> oldReveals_;  // their eye buttons
    QTimer* hideTimer_ = nullptr;
    int revealMs_ = 30'000;
};

}  // namespace vault::ui
