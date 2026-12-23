#pragma once

#include <QWidget>

#include <string>

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {

class StrengthBar;
class ToggleSwitch;

// The first-run "Create your vault" card: a master password with a live strength check, a
// confirm box, the requirements (vault::core::check_master_password), a no-recovery warning
// to acknowledge, and Create vault. What's typed is never kept: it's scored through temporary
// copies that are wiped, and both boxes are cleared on Create and whenever the screen is reset.
class SetupScreen : public QWidget {
    Q_OBJECT

public:
    explicit SetupScreen(QWidget* parent = nullptr);

    void reset();  // clears both boxes, hides the passwords and puts the cursor in the first box

    // Create vault asks AppWindow (createRequested), which takes the password once: both boxes
    // are cleared at once (see master_input.h; the caller wipes the result).
    [[nodiscard]] std::string takePassword();
    void setBusy(bool busy);                // "Creating your vault…" while the key is derived
    void showProblem(const QString& text);  // creating failed (the boxes are empty again)
    // L3: the language list at the bottom of the card ("system" or a code), set from the
    // preferences without announcing it; choosing one sends languageChosen.
    void setLanguage(const QString& code);

signals:
    void createRequested();
    void restoreRequested();  // B1: "Restore from a backup" (a new PC, or a lost vault file)
    void languageChosen(const QString& code);  // L3: VAULT saves it and starts again in it

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct Requirement {
        QWidget* row = nullptr;
        QLabel* icon = nullptr;
        QLabel* text = nullptr;
        bool met = false;
        bool shown = false;
    };

    QLineEdit* passwordBox(const QString& placeholder, QAction** eye);
    Requirement requirement(const QString& text, QWidget* parent);
    void setMet(Requirement& requirement, bool met);
    void setVisible(QLineEdit* box, QAction* eye, bool visible);
    void fitCard();                         // tall enough for every wrapped line
    void update();
    void updateCapsLock();
    void create();

    QWidget* card_ = nullptr;
    QComboBox* language_ = nullptr;
    QLineEdit* password_ = nullptr;
    QLineEdit* confirm_ = nullptr;
    QAction* passwordEye_ = nullptr;
    QAction* confirmEye_ = nullptr;
    StrengthBar* strengthBar_ = nullptr;
    QLabel* strengthLabel_ = nullptr;
    QLabel* strengthHint_ = nullptr;
    QLabel* matchNote_ = nullptr;
    QLabel* capsNote_ = nullptr;
    Requirement longEnough_;
    Requirement strongEnough_;
    Requirement matches_;
    ToggleSwitch* understood_ = nullptr;
    QPushButton* createButton_ = nullptr;
    QLabel* problem_ = nullptr;
    bool busy_ = false;
};

}  // namespace vault::ui
