#include "ui/native_window.h"

#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QWidget>

#include "ui/palette.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // stop windows.h defining min/max macros
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace vault::ui {

namespace {

void applyCorners(QWidget* window, const QColor* border) {
#ifdef Q_OS_WIN
    const auto hwnd = reinterpret_cast<HWND>(window->winId());  // the native window handle
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    if (border != nullptr) {
        // COLORREF stores colours as 0x00BBGGRR.
        const COLORREF colour = RGB(border->red(), border->green(), border->blue());
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &colour, sizeof(colour));
    }
#else
    (void)window;
    (void)border;
#endif
}

// Watches every widget in the app; when a tooltip or pop-up menu is about to appear
// for the first time, rounds its corners. (Qt creates these windows itself, so we
// can't call requestRoundedCorners() on them directly.)
class PopupRounder : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && watched->isWidgetType()) {
            auto* widget = static_cast<QWidget*>(watched);
            const Qt::WindowType type = widget->windowType();
            if (widget->isWindow() && (type == Qt::ToolTip || type == Qt::Popup)
                && !widget->property("vaultRounded").toBool()) {
                widget->setProperty("vaultRounded", true);  // only once per window
                requestRoundedCorners(widget, QColor(palette::kBorderDefault));
            }
        }
        return QObject::eventFilter(watched, event);  // never swallow the event
    }
};

}  // namespace

void requestRoundedCorners(QWidget* window) {
    applyCorners(window, nullptr);
}

void requestRoundedCorners(QWidget* window, const QColor& border) {
    applyCorners(window, &border);
}

void roundAllPopups(QObject* parent) {
    qApp->installEventFilter(new PopupRounder(parent));
}

}  // namespace vault::ui
