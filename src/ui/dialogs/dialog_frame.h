#pragma once

class QDialog;

namespace vault::ui {

// Gives a dialog VAULT's look: no white Windows title bar, the palette card background
// and rounded corners. The dialog opens centred over its parent window; Esc closes it.
void makeDialogFrame(QDialog* dialog);

}  // namespace vault::ui
