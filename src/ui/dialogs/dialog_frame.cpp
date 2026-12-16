#include "ui/dialogs/dialog_frame.h"

#include <QColor>
#include <QDialog>

#include "ui/native_window.h"
#include "ui/palette.h"

namespace vault::ui {

void makeDialogFrame(QDialog* dialog) {
    dialog->setObjectName("vaultDialog");
    dialog->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog->setModal(true);  // the rest of VAULT waits until the dialog is closed
    requestRoundedCorners(dialog, QColor(palette::kBorderDefault));  // Windows draws the outline
}

}  // namespace vault::ui
