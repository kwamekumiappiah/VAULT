#pragma once

#include <QWidget>

#include <string>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace vault::ui {

// The Unlock screen: the master password for the vault file on this PC.
// It never checks the password itself: Unlock asks AppWindow (unlockRequested), which takes the
// password once (takePassword: the box is cleared at once) and reports back with setBusy,
// showWrongPassword or showProblem.
class UnlockScreen : public QWidget {
    Q_OBJECT

public:
    explicit UnlockScreen(QWidget* parent = nullptr);

    // Clears the box and any message and puts the cursor in it. Called every time the screen is
    // shown; a running "try again" wait is kept (it's about the attempts, not the screen).
    void reset();
    void setMessage(const QString& text);  // a plain note under the box (e.g. why VAULT locked)

    [[nodiscard]] std::string takePassword();  // see master_input.h; the caller wipes it
    void setBusy(bool busy);                   // "Unlocking…" while the key is derived
    // A wrong password: the card shakes, and Unlock waits `waitSeconds` (0 = no wait).
    void showWrongPassword(int waitSeconds);
    void showProblem(const QString& text);     // anything else (file damaged, already open...)
    // Whether to offer "Forgot master password?" (R6: only if the vault has a recovery key).
    void setRecoveryAvailable(bool available);
    // L3: the language list at the bottom of the card ("system" or a code), set from the
    // preferences without announcing it; choosing one sends languageChosen.
    void setLanguage(const QString& code);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void unlockRequested();
    void forgotPasswordRequested();  // "Forgot master password?"
    void restoreRequested();         // B1: "Restore from a backup"
    void languageChosen(const QString& code);  // L3: VAULT saves it and starts again in it

private:
    void onUnlockClicked();
    void updateButton();
    void tick();  // the "try again" countdown

    QWidget* card_ = nullptr;
    QLineEdit* passwordEdit_ = nullptr;
    QPushButton* unlockButton_ = nullptr;
    QPushButton* forgotButton_ = nullptr;
    QLabel* capsNote_ = nullptr;
    QLabel* message_ = nullptr;
    QComboBox* language_ = nullptr;
    QTimer* waitTimer_ = nullptr;
    int waitLeft_ = 0;
    bool busy_ = false;
};

}  // namespace vault::ui
