#pragma once

namespace vault::ui {

// Whether Caps Lock is on right now (asks Windows; false elsewhere). For the "Caps Lock is on"
// note under master password boxes.
bool capsLockOn();

}  // namespace vault::ui
