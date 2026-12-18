#pragma once

#include <QStringList>

#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QPushButton;
class QStackedWidget;
class QVariantAnimation;

namespace vault::ui {

class CountdownBar;

// Deleting one item, made hard to do by accident (like deleting a category):
// - Cancel is the default button, so Enter never deletes.
// - Delete doesn't act at once: a red bar drains for 5 s, and Cancel (or Esc) stops it at
//   any point. Only when the bar runs out does exec() return Accepted.
// After that the screen still offers Undo for a few seconds.
class DeleteItemDialog : public VaultDialog {
    Q_OBJECT

public:
    DeleteItemDialog(const QString& title, QWidget* parent);
    // Several at once (X1): "Delete 5 credentials?", with their titles listed.
    DeleteItemDialog(const QStringList& titles, QWidget* parent);

    // Esc / ✕ while the bar drains stop it (the dialog stays open); otherwise they close it.
    void reject() override;
    void done(int result) override;

private:
    void startCountdown();
    void stopCountdown();  // back to Cancel / Delete; nothing was deleted

    QString what_;  // “Netflix”, or “5 credentials”
    QStackedWidget* footer_ = nullptr;  // page 0: Cancel / Delete; page 1: the draining bar
    QPushButton* cancelButton_ = nullptr;
    QPushButton* deleteButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QLabel* countdownText_ = nullptr;
    CountdownBar* bar_ = nullptr;
    QVariantAnimation* countdown_ = nullptr;
    bool counting_ = false;
};

}  // namespace vault::ui
