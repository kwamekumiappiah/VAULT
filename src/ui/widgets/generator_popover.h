#pragma once

#include <QFrame>
#include <QPointer>
#include <QString>
#include <string>

#include "core/password_generator.h"

class QButtonGroup;
class QLabel;
class QPushButton;
class QSlider;
class QVariantAnimation;

namespace vault::ui {

class NumberBox;
class StrengthBar;

// The editor's 🎲: a small generator that floats under the Password field. Strong / Memorable /
// PIN, the length, the kinds of characters (Strong only), the password with ⟳ and its strength.
// "Use password" (or Enter) hands it to the editor; Esc, Cancel or a click elsewhere close it.
// The password comes from the core (core/password_generator.h), and is wiped when it closes.
// The options stay as you left them while VAULT runs (they aren't secret).
// A child of the window, drawn over everything; it fades in and drops into place (kFast).
class GeneratorPopover : public QFrame {
    Q_OBJECT

public:
    explicit GeneratorPopover(QWidget* window);
    ~GeneratorPopover() override;

    // Opens under `anchor` (the Password field) with a fresh password. A click on `toggle` (the
    // 🎲 that opened it) while it is open only closes it.
    void open(QWidget* anchor, QWidget* toggle);
    void dismiss();              // closes it and wipes the password

signals:
    void used(const QString& password);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;  // keeps clicks on its empty parts to itself

private:
    enum class Mode { Password, Passphrase, Pin };

    void chooseMode(Mode mode);
    void syncControls();
    void setLength(int value);
    void optionsTouched();  // the shown password stays; only ⟳ (or opening) makes a new one
    void generate(bool animate = true);
    void showPassword();
    void place();
    void wipe();

    Mode mode_ = Mode::Password;
    core::GeneratorOptions options_;
    core::PassphraseOptions passphrase_;
    int pinLength_ = 6;
    std::string current_;
    double entropy_ = 0;
    bool syncing_ = false;

    QButtonGroup* modes_ = nullptr;
    QLabel* lengthName_ = nullptr;
    NumberBox* lengthBox_ = nullptr;  // type the length, or drag the slider
    QLabel* lengthValue_ = nullptr;   // "characters", "words" or "digits"
    QLabel* staleNote_ = nullptr;     // options changed since this password was made
    QSlider* slider_ = nullptr;
    QWidget* kinds_ = nullptr;
    QButtonGroup* kindButtons_ = nullptr;  // not exclusive: A-Z, a-z, 0-9, !@#
    QLabel* password_ = nullptr;
    StrengthBar* bar_ = nullptr;
    QLabel* verdict_ = nullptr;
    QPushButton* useButton_ = nullptr;
    QVariantAnimation* opening_ = nullptr;
    QVariantAnimation* scramble_ = nullptr;
    QPointer<QWidget> anchor_;
    QPointer<QWidget> toggle_;
    int targetY_ = 0;
};

}  // namespace vault::ui
