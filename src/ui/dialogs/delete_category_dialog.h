#pragma once

#include <QStringList>

#include "ui/dialogs/dialog_frame.h"

class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QStackedWidget;
class QVariantAnimation;

namespace vault::ui {

class CountdownBar;

// Deleting a category, made hard to do by accident:
// - Two choices: delete the category only (its items move to Uncategorized), or delete the
//   category AND its items, which can't be undone.
// - Deleting with the items needs a random 10-character code typed first.
// - Delete doesn't act at once: a red bar drains (5 s, or 10 s with the items) and Cancel
//   (or Esc) stops it at any point. Only when the bar runs out does exec() return Accepted.
class DeleteCategoryDialog : public VaultDialog {
    Q_OBJECT

public:
    enum class Choice { CategoryOnly, WithItems };

    // `itemTitles`: the titles of the category's items (for the warning); may be empty.
    DeleteCategoryDialog(const QString& name, const QStringList& itemTitles, QWidget* parent);

    Choice choice() const { return choice_; }

    // Esc / ✕ while the bar drains stop it (the dialog stays open); otherwise they close it.
    void reject() override;
    void done(int result) override;

protected:
    // Clicking anywhere on a choice card picks it; the typed-check field fills its holder.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateChoice();       // shows or hides the warning and the typed check
    bool typedNameMatches() const;
    void startCountdown();
    void stopCountdown();      // back to the choices; nothing was deleted
    void shakeConfirmField();

    QString name_;
    QString code_;  // the random code to type before deleting the items
    int itemCount_ = 0;
    Choice choice_ = Choice::CategoryOnly;

    QFrame* onlyCard_ = nullptr;
    QFrame* withItemsCard_ = nullptr;
    QRadioButton* onlyChoice_ = nullptr;
    QRadioButton* withItemsChoice_ = nullptr;
    QWidget* dangerBox_ = nullptr;  // the warning and the typed check (with the items only)
    QLineEdit* confirmEdit_ = nullptr;
    QStackedWidget* footer_ = nullptr;  // page 0: Cancel / Delete; page 1: the draining bar
    QPushButton* deleteButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QLabel* countdownText_ = nullptr;
    CountdownBar* bar_ = nullptr;
    QVariantAnimation* countdown_ = nullptr;
    QVariantAnimation* shake_ = nullptr;
    int shakeBaseX_ = 0;
    bool counting_ = false;
};

}  // namespace vault::ui
