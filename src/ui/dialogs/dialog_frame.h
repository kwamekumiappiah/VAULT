#pragma once

#include <QDialog>
#include <QPointer>

class QVariantAnimation;

namespace vault::ui {

// Gives a dialog VAULT's look: no white Windows title bar, the palette card background
// and rounded corners. The dialog opens centred over its parent window; Esc closes it.
void makeDialogFrame(QDialog* dialog);

// Base class for VAULT's dialogs: VAULT's frame (makeDialogFrame), plus motion.
// - Opening: the window behind dims, and the dialog fades in while rising into place.
// - Closing (Save, Cancel, Esc, ✕): the reverse: the dialog sinks back down while fading
//   out, and the window behind brightens again; then it closes for real.
// With motion switched off (motion::enabled()) the dim simply appears and disappears.
class VaultDialog : public QDialog {
public:
    explicit VaultDialog(QWidget* parent);

    // Called by accept(), reject() and exec()'s Esc handling: fades out, then closes.
    void done(int result) override;

protected:
    void showEvent(QShowEvent* event) override;

private:
    void setStep(qreal t);  // 0 = hidden (lower down), 1 = fully open: opacity, dim and position

    QVariantAnimation* fade_ = nullptr;
    QPointer<QWidget> dim_;  // covers the window behind (belongs to that window)
    QPoint target_;          // where Qt placed the dialog
    bool moving_ = false;    // the step also moves the dialog (off once it's in place)
    bool closing_ = false;
};

}  // namespace vault::ui
