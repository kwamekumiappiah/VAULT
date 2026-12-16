#include "ui/dialogs/dialog_frame.h"

#include <QDialog>

namespace vault::ui {

void makeDialogFrame(QDialog* dialog) {
    dialog->setObjectName("vaultDialog");
    dialog->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog->setModal(true);  // the rest of VAULT waits until the dialog is closed
    // Rounded corners and the palette outline are applied when the dialog is shown (see
    // roundAllPopups in native_window.cpp). Asking for the native window handle here, before
    // the dialog exists on screen, made Qt turn the main window's content into a separate
    // native window, which then covered the window edges and broke resizing.
}

}  // namespace vault::ui
