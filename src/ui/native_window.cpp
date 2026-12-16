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

void applyCorners(QWidget* window, const QColor* border, bool round = true) {
#ifdef Q_OS_WIN
    const auto hwnd = reinterpret_cast<HWND>(window->winId());  // the native window handle
    const DWM_WINDOW_CORNER_PREFERENCE corners = round ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    if (border != nullptr) {
        // COLORREF stores colours as 0x00BBGGRR.
        const COLORREF colour = RGB(border->red(), border->green(), border->blue());
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &colour, sizeof(colour));
    }
#else
    (void)window;
    (void)border;
    (void)round;
#endif
}

// Watches every widget in the app; when a tooltip, pop-up menu or VAULT dialog appears for
// the first time, rounds its corners. Menus draw their own, rounder (12 px) corners: their
// window is made see-through and the stylesheet paints a rounded panel in it, so Windows is
// told not to round them (its own rounding is only about 8 px). It waits until the window is shown: asking for a native
// window handle earlier (e.g. in a constructor) can make Qt turn other widgets into native
// windows too, which breaks the main window's edge resizing.
class PopupRounder : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        // Before a tooltip or menu window is created: no old-style rectangular drop shadow.
        // Windows would draw it under the rounded corners, so a square corner pokes out.
        if (event->type() == QEvent::Polish && watched->isWidgetType()) {
            auto* widget = static_cast<QWidget*>(watched);
            const Qt::WindowType type = widget->windowType();
            if (widget->isWindow() && (type == Qt::ToolTip || type == Qt::Popup)
                && !widget->testAttribute(Qt::WA_WState_Created)
                && !widget->windowFlags().testFlag(Qt::NoDropShadowWindowHint)) {
                widget->setWindowFlag(Qt::NoDropShadowWindowHint);
                if (widget->inherits("QMenu")) {
                    // See-through corners outside the panel (Windows only makes a frameless
                    // window see-through).
                    widget->setWindowFlag(Qt::FramelessWindowHint);
                    widget->setAttribute(Qt::WA_TranslucentBackground);
                }
            }
        }
        if (event->type() == QEvent::Show && watched->isWidgetType()) {
            auto* widget = static_cast<QWidget*>(watched);
            const Qt::WindowType type = widget->windowType();
            const bool vaultDialog = type == Qt::Dialog && widget->objectName() == "vaultDialog";
            if (widget->isWindow() && (type == Qt::ToolTip || type == Qt::Popup || vaultDialog)
                && !widget->property("vaultRounded").toBool()) {
                widget->setProperty("vaultRounded", true);  // only once per window
                if (widget->inherits("QMenu") && widget->testAttribute(Qt::WA_TranslucentBackground)) {
                    applyCorners(widget, nullptr, false);  // the stylesheet draws its corners
                } else {
                    requestRoundedCorners(widget, QColor(palette::kBorderDefault));
                }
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
