#pragma once

#include <QWidget>

class QAction;
class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {

class StrengthBar;
class ToggleSwitch;

// TEMPORARY: setup UI only, nothing is stored. Real vault creation in M16.
// The first-run "Create your vault" card: a master password with a live strength check, a
// confirm box, the requirements (vault::core::check_master_password), a no-recovery warning
// to acknowledge, and Create vault. What's typed is never kept: it's scored through temporary
// copies that are wiped, and both boxes are cleared on Create and whenever the screen is reset.
class SetupScreen : public QWidget {
    Q_OBJECT

public:
    explicit SetupScreen(QWidget* parent = nullptr);

    void reset();  // clears both boxes, hides the passwords and puts the cursor in the first box

signals:
    void createRequested();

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
    static void spaceDots(QLineEdit* box);  // room between hidden dots; none for the placeholder
    void fitCard();                         // tall enough for every wrapped line
    void update();
    void updateCapsLock();
    void create();

    QWidget* card_ = nullptr;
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
};

}  // namespace vault::ui
