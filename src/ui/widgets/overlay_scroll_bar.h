#pragma once

#include <QScrollBar>

class QAbstractScrollArea;
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class QTimer;

namespace vault::ui {

// A thin scrollbar that floats just right of a list, in the padding of the card around it
// (`host`), instead of taking a lane inside the list, so the rows can use the list's full
// width and the bar never covers them (like Windows 11 lists). It appears
// while the mouse is over the list or the list scrolls, and hides again after a moment.
// It mirrors the list's own (hidden) scrollbar both ways, so wheel, keys and dragging all
// stay in step.
class OverlayScrollBar : public QScrollBar {
    Q_OBJECT

public:
    OverlayScrollBar(QAbstractScrollArea* area, QWidget* host);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void place();
    void reveal();  // show now, hide after a moment unless the mouse stays on it

    QAbstractScrollArea* area_;
    QWidget* host_;
    QTimer* hideTimer_;
    QGraphicsOpacityEffect* opacity_ = nullptr;
    QPropertyAnimation* fade_ = nullptr;
    void fadeOut();
};

}  // namespace vault::ui
