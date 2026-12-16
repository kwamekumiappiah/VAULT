#include "ui/dialogs/dialog_frame.h"

#include <QPainter>
#include <QShowEvent>
#include <QVariantAnimation>

#include "ui/motion.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kRise = 24;          // px the dialog rises while it fades in
constexpr qreal kDimAlpha = 0.55;  // how dark the window behind gets

// A see-through dark layer over the window behind an open dialog. It ignores the mouse
// (the dialog is modal anyway) and follows that window's size.
class DimLayer : public QWidget {
public:
    explicit DimLayer(QWidget* window) : QWidget(window) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(window->rect());
        window->installEventFilter(this);
        raise();
        show();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == parentWidget() && event->type() == QEvent::Resize) {
            setGeometry(parentWidget()->rect());
        }
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent*) override {
        QColor shade(palette::kBgMain);
        shade.setAlphaF(static_cast<float>(kDimAlpha * property("dimStrength").toReal()));
        QPainter painter(this);
        painter.fillRect(rect(), shade);
    }
};

}  // namespace

void makeDialogFrame(QDialog* dialog) {
    dialog->setObjectName("vaultDialog");
    dialog->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog->setModal(true);  // the rest of VAULT waits until the dialog is closed
    // Rounded corners and the palette outline are applied when the dialog is shown (see
    // roundAllPopups in native_window.cpp). Asking for the native window handle here, before
    // the dialog exists on screen, made Qt turn the main window's content into a separate
    // native window, which then covered the window edges and broke resizing.
}

VaultDialog::VaultDialog(QWidget* parent) : QDialog(parent), fade_(new QVariantAnimation(this)) {
    makeDialogFrame(this);
    fade_->setStartValue(0.0);
    fade_->setEndValue(1.0);
    connect(fade_, &QVariantAnimation::valueChanged, this, [this](const QVariant& t) { setStep(t.toReal()); });
}

void VaultDialog::setStep(qreal t) {
    setWindowOpacity(t);
    if (moving_) {
        move(target_.x(), target_.y() + qRound((1.0 - t) * kRise));
    }
    if (dim_ != nullptr) {
        dim_->setProperty("dimStrength", t);
        dim_->update();
    }
}

void VaultDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (event->spontaneous()) {
        return;  // shown again after the app was minimised: nothing to animate
    }
    closing_ = false;
    // Dim the window behind, so the dialog clearly comes forward.
    QWidget* behind = parentWidget() != nullptr ? parentWidget()->window() : nullptr;
    if (behind != nullptr && dim_ == nullptr) {
        dim_ = new DimLayer(behind);
    }
    if (!motion::enabled()) {
        setStep(1.0);
        return;
    }
    // Qt has already centred the dialog: start lower and see-through, then rise into place.
    target_ = pos();
    moving_ = true;
    fade_->stop();
    fade_->setDuration(motion::kEmphasis);
    fade_->setEasingCurve(motion::easing());
    fade_->setDirection(QAbstractAnimation::Forward);
    setStep(0.0);
    fade_->start();
}

void VaultDialog::done(int result) {
    auto finish = [this, result] {
        if (dim_ != nullptr) {
            dim_->deleteLater();
        }
        QDialog::done(result);
        setWindowOpacity(1.0);  // ready if the same dialog is shown again
    };
    if (!motion::enabled() || !isVisible()) {
        finish();
        return;
    }
    if (closing_) {
        return;  // already fading out (e.g. Esc pressed twice)
    }
    closing_ = true;
    // Closing is opening played backwards: it sinks back down as it fades. If it was still
    // rising, it turns round from where it is; otherwise it starts from where it sits now.
    if (fade_->state() != QAbstractAnimation::Running) {
        target_ = pos();
    }
    moving_ = true;
    const qreal from = windowOpacity();
    fade_->stop();
    fade_->setDuration(motion::kNormal);
    fade_->setEasingCurve(motion::easing());  // the opening's curve played backwards: a mirror image
    fade_->setDirection(QAbstractAnimation::Backward);
    fade_->setCurrentTime(qRound(from * fade_->duration()));
    connect(fade_, &QVariantAnimation::finished, this, finish, Qt::SingleShotConnection);
    fade_->start();
}

}  // namespace vault::ui
