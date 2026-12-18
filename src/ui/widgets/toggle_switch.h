#pragma once

#include <QAbstractButton>

class QVariantAnimation;

namespace vault::ui {

// An on/off switch like Windows' own (docs/design/reference/settings.png): a rounded track,
// blue when on, with a white knob that slides across when it changes (motion::kFast).
// Space or a click toggles it; it has no text of its own (the row beside it explains it).
class ToggleSwitch : public QAbstractButton {
    Q_OBJECT

public:
    explicit ToggleSwitch(QWidget* parent = nullptr);

    QSize sizeHint() const override { return {44, 24}; }

    // Sets it without the slide (e.g. when the page is filled in).
    void setCheckedNow(bool checked);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    qreal position_ = 0.0;  // 0 = off (knob left) .. 1 = on (knob right)
    QVariantAnimation* slide_ = nullptr;
};

}  // namespace vault::ui
