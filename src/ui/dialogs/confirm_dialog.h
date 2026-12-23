#pragma once

#include "ui/dialogs/dialog_frame.h"

namespace vault::ui {

// "Are you sure?" dialog for actions that remove something. The confirm button is red
// (palette danger). Cancel is the default, so Enter or Esc never deletes by accident.
class ConfirmDialog : public VaultDialog {
    Q_OBJECT

public:
    // `cancelText`: the safe choice's label ("Cancel", or e.g. "Keep editing"). `danger` false: the
    // confirm button is the ordinary blue one, for a choice that removes nothing.
    ConfirmDialog(const QString& title, const QString& message, const QString& confirmText, QWidget* parent,
                  const QString& cancelText = QStringLiteral("Cancel"), bool danger = true);
};

}  // namespace vault::ui
