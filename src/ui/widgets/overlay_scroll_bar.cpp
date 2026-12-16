#include "ui/widgets/overlay_scroll_bar.h"

#include <QAbstractScrollArea>
#include <QEvent>
#include <QTimer>

namespace vault::ui {

namespace {
constexpr int kWidth = 6;
constexpr int kGap = 2;          // from the list's right edge (the rows' cards are 4 px further in)
constexpr int kInset = 4;        // from the list's top and bottom
constexpr int kHideAfterMs = 1200;
}  // namespace

OverlayScrollBar::OverlayScrollBar(QAbstractScrollArea* area, QWidget* host)
    : QScrollBar(Qt::Vertical, host), area_(area), host_(host), hideTimer_(new QTimer(this)) {
    setObjectName("overlayScroll");
    QScrollBar* inner = area->verticalScrollBar();
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // still scrolls; just not drawn

    // Mirror the hidden scrollbar both ways.
    connect(inner, &QScrollBar::rangeChanged, this, [this, inner](int min, int max) {
        setRange(min, max);
        setPageStep(inner->pageStep());
        setSingleStep(inner->singleStep());
        if (max <= min) {
            hide();
        }
    });
    connect(inner, &QScrollBar::valueChanged, this, [this](int value) {
        setValue(value);
        reveal();
    });
    connect(this, &QScrollBar::valueChanged, inner, &QScrollBar::setValue);

    hideTimer_->setSingleShot(true);
    hideTimer_->setInterval(kHideAfterMs);
    connect(hideTimer_, &QTimer::timeout, this, [this] {
        if (underMouse() || isSliderDown()) {
            hideTimer_->start();  // still in use: look again later
        } else {
            hide();
        }
    });

    area->installEventFilter(this);
    area->viewport()->installEventFilter(this);
    host->installEventFilter(this);
    hide();
}

void OverlayScrollBar::place() {
    // Where the list is inside the host (the list may sit a few widgets deep).
    const QPoint topRight = area_->mapTo(host_, QPoint(area_->width(), 0));
    setGeometry(topRight.x() + kGap, topRight.y() + kInset, kWidth, std::max(0, area_->height() - 2 * kInset));
    raise();
}

void OverlayScrollBar::reveal() {
    if (maximum() <= minimum()) {
        return;  // nothing to scroll
    }
    place();
    show();
    hideTimer_->start();
}

bool OverlayScrollBar::eventFilter(QObject* watched, QEvent* event) {
    switch (event->type()) {
    case QEvent::Resize:
    case QEvent::Move:
        if (watched == area_ || watched == host_) {
            place();
        }
        break;
    case QEvent::Enter:
    case QEvent::MouseMove:
    case QEvent::Wheel:
        reveal();
        break;
    default:
        break;
    }
    return QScrollBar::eventFilter(watched, event);
}

}  // namespace vault::ui
