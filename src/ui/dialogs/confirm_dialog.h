#pragma once

#include <QDialog>

namespace vault::ui {

// "Are you sure?" dialog for actions that remove something. The confirm button is red
// (palette danger). Cancel is the default, so Enter or Esc never deletes by accident.
class ConfirmDialog : public QDialog {
    Q_OBJECT

public:
    ConfirmDialog(const QString& title, const QString& message, const QString& confirmText, QWidget* parent);
};

}  // namespace vault::ui
