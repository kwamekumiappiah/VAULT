#pragma once

#include <string>

class QLineEdit;
class QWidget;

namespace vault::ui {

// Takes the master password out of a password box, for one use:
//   - normalized (Unicode NFC), so "é" typed as one character or as "e" + accent is the same
//     password on every PC and keyboard;
//   - as UTF-8 bytes in a std::string, which the caller wipes (core::wipe_secret) right after use;
//   - the box is cleared, and the temporary QString / QByteArray copies made here are zeroed.
// One limit we can't change: Qt keeps its own copy of the text while it is in the box. Clearing
// the box releases it; that's also why the box is cleared at once.
[[nodiscard]] std::string takeMasterPassword(QLineEdit* box);

// Normalizes and converts like takeMasterPassword, without clearing the box (for scoring a new
// master password while it's typed). The caller wipes the result.
[[nodiscard]] std::string masterPasswordBytes(const QLineEdit* box);

// Room between the dots of a hidden password, so they can be counted; none for the placeholder
// or a shown password. Follows the box's typing from then on; call it again after changing the
// box's echo mode (show / hide).
void spaceOutDots(QLineEdit* box);

// A short left-right shake (a wrong password). Nothing happens with Reduce motion.
void shakeWidget(QWidget* widget);

}  // namespace vault::ui
