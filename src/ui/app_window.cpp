#include "ui/app_window.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QScreen>
#include <QShortcut>
#include <QLineEdit>
#include <QKeyEvent>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // stop windows.h defining min/max macros, which break std::min
#endif
#include <windows.h>
#include <windowsx.h>  // GET_X_LPARAM / GET_Y_LPARAM
#endif

#include "core/demo_data.h"
#include "core/entry_list.h"
#include "ui/native_window.h"
#include "ui/screens/unlock_screen.h"
#include "ui/glass.h"
#include "ui/layout_metrics.h"
#include "ui/screens/vault_screen.h"
#include "ui/screens/generator_page.h"
#include "ui/services/clipboard_guard.h"
#include "ui/widgets/ambient_background.h"
#include "ui/widgets/sidebar.h"
#include "ui/widgets/title_bar.h"
#include "ui/widgets/toast.h"
#include "ui/widgets/command_palette.h"

namespace vault::ui {

namespace {
constexpr int kDesignWidth = 1600;   // default size, from docs/design/reference/vault-main.png
constexpr int kDesignHeight = 940;
constexpr int kMinWidth = 1100;
constexpr int kMinHeight = 700;
}  // namespace

AppWindow::AppWindow(QWidget* parent) : QMainWindow(parent) {
    setObjectName("appWindow");
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);  // no Windows title bar; we draw our own
    // First, before any screen builds its menus: tooltips and menus get rounded corners, which
    // must be set up before Qt first prepares a menu (see native_window.cpp).
    roundAllPopups(this);

    // The window's background: deep navy with soft blue light, the banner and the panels'
    // glow. The glass panels are see-through, so this shows through them.
    ambient_ = new AmbientBackground(this);
    QWidget* root = ambient_;
    root->setObjectName("appRoot");

    titleBar_ = new TitleBar(this, root);
    stack_ = new QStackedWidget(root);
    unlockScreen_ = new UnlockScreen(stack_);
    vaultScreen_ = new VaultScreen(stack_);
    stack_->addWidget(unlockScreen_);
    stack_->addWidget(vaultScreen_);

    // The vault's sidebar is a floating card on the left, from level with the search box down
    // to level with the panels' bottom; the top bar and the screens sit to its right.
    sidebarHost_ = new QWidget(root);
    auto* sidebarLayout = new QVBoxLayout(sidebarHost_);
    sidebarLayout->setContentsMargins(layout::kEdge, TitleBar::contentTop(), 0, layout::kEdge);
    sidebarLayout->addWidget(vaultScreen_->sidebar());
    sidebarHost_->hide();  // only while the vault is unlocked

    auto* right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    right->addWidget(titleBar_);
    right->addWidget(stack_, 1);

    auto* layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sidebarHost_);
    layout->addLayout(right, 1);
    setCentralWidget(root);

    // The glass panels glow softly into the background, and the banner follows the vault's
    // layout as the window changes size.
    for (QWidget* panel : vaultScreen_->glassPanels()) {
        ambient_->addGlowPanel(panel);
    }
    ambient_->addGlowPanel(vaultScreen_->sidebar());
    connect(vaultScreen_, &VaultScreen::bannerAreaChanged, this, &AppWindow::placeBanner);

    // The toast floats on top of the content (not in the layout).
    toast_ = new Toast(root);
    palette_ = new CommandPalette(root);

    setWindowTitle("VAULT");
    setMinimumSize(kMinWidth, kMinHeight);
    if (const QScreen* screen = this->screen()) {
        // The design's size, shrunk to fit this screen, and centred.
        const QRect available = screen->availableGeometry();
        const int width = std::min(kDesignWidth, available.width() * 92 / 100);
        const int height = std::min(kDesignHeight, available.height() * 92 / 100);
        resize(width, height);
        move(available.center() - QPoint(this->width() / 2, this->height() / 2));
    } else {
        resize(kDesignWidth, kDesignHeight);
    }

    clipboard_ = new ClipboardGuard(this);

    // TEMPORARY: demo data until real storage and unlock (M14/M16).
    vault_.categories = core::demo_categories();
    vault_.entries = core::demo_entries();
    core::adopt_order(vault_.entries, core::SortOrder::NameAscending);  // "My order" starts A to Z

    connect(unlockScreen_, &UnlockScreen::unlockRequested, this, &AppWindow::showVault);
    connect(vaultScreen_, &VaultScreen::lockRequested, this, &AppWindow::lock);
    connect(vaultScreen_, &VaultScreen::quitRequested, this, [this] {
        lock();   // wipe the clipboard and clear the screens first
        close();
    });
    connect(vaultScreen_, &VaultScreen::copyRequested, this, &AppWindow::onCopyRequested);
    connect(vaultScreen_, &VaultScreen::notify, this, [this](const QString& message) { toast_->showMessage(message); });
    connect(vaultScreen_, &VaultScreen::undoOffered, this,
            [this](const QString& message, int durationMs) { toast_->showAction(message, "Undo", durationMs); });
    connect(vaultScreen_, &VaultScreen::undoClosed, toast_, &Toast::dismissAction);
    connect(toast_, &Toast::actionTriggered, vaultScreen_, &VaultScreen::undoDelete);
    // The top search box opens the command palette (it no longer filters the list as you type;
    // the palette's "Show all results" does that).
    connect(titleBar_, &TitleBar::searchTextChanged, this, [this] { updatePalette(); });
    titleBar_->searchBox()->installEventFilter(this);
    connect(palette_, &CommandPalette::closeRequested, this, [this] {
        titleBar_->clearSearch();
        vaultScreen_->focusList();
    });
    connect(titleBar_, &TitleBar::maximizeClicked, this, &AppWindow::toggleMaximized);

    auto* lockShortcut = new QShortcut(QKeySequence("Ctrl+L"), this);
    connect(lockShortcut, &QShortcut::activated, this, [this] {
        if (stack_->currentWidget() == vaultScreen_) {  // only when unlocked
            lock();
        }
    });

    auto* searchShortcut = new QShortcut(QKeySequence("Ctrl+K"), this);
    connect(searchShortcut, &QShortcut::activated, titleBar_, &TitleBar::focusSearch);

    connect(clipboard_, &ClipboardGuard::countdownStarted, toast_, &Toast::startCountdown);
    connect(clipboard_, &ClipboardGuard::countdownTick, this, [this](int secondsLeft) {
        // Shown like a clock: "0:20", "0:19", ... ("%2" is padded to two digits with '0').
        toast_->setCountdownText(QString::fromUtf8("Password copied · Auto-clear %1:%2")
                                     .arg(secondsLeft / 60)
                                     .arg(secondsLeft % 60, 2, 10, QLatin1Char('0')));
    });
    connect(clipboard_, &ClipboardGuard::cleared, this, [this] { toast_->showMessage("Clipboard cleared."); });
    connect(clipboard_, &ClipboardGuard::cancelled, toast_, &Toast::dismiss);
    // The generator's "This Session" card shows the same countdown, with a Clear now button.
    GeneratorPage* generator = vaultScreen_->generatorPage();
    connect(clipboard_, &ClipboardGuard::countdownStarted, generator, &GeneratorPage::clipboardStarted);
    connect(clipboard_, &ClipboardGuard::countdownTick, generator, &GeneratorPage::clipboardTick);
    connect(clipboard_, &ClipboardGuard::cleared, generator, &GeneratorPage::clipboardIdle);
    connect(clipboard_, &ClipboardGuard::cancelled, generator, &GeneratorPage::clipboardIdle);
    connect(generator, &GeneratorPage::clearClipboardRequested, clipboard_, &ClipboardGuard::clearNow);
    connect(qApp, &QCoreApplication::aboutToQuit, clipboard_, &ClipboardGuard::clearNow);

    // Switching to another app or minimizing VAULT hides a revealed password at once.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) {
            vaultScreen_->hideRevealedPassword();
        }
    });

    lock();  // the app always starts locked
}

void AppWindow::showVault() {
    vaultScreen_->loadVault(&vault_);
    titleBar_->setSearchEnabled(true);
    stack_->setCurrentWidget(vaultScreen_);
    sidebarHost_->show();
    placeBanner();
    vaultScreen_->focusList();
}

void AppWindow::placeBanner() {
    if (stack_->currentWidget() != vaultScreen_) {
        ambient_->setBannerRect({});
        return;
    }
    // From the window's top (behind the search row) down to just past the cards' tops.
    QRect area = vaultScreen_->bannerArea();
    area.translate(vaultScreen_->mapTo(ambient_, QPoint(0, 0)));
    area.setTop(0);
    ambient_->setBannerRect(area);
}

void AppWindow::lock() {
    clipboard_->clearNow();              // wipe a pending password first
    palette_->clear();                   // its lines hold item titles
    titleBar_->setSearchEnabled(false);  // hide and clear the vault search
    vaultScreen_->clearSensitiveData();  // clear first, then hide
    sidebarHost_->hide();
    unlockScreen_->reset();
    stack_->setCurrentWidget(unlockScreen_);
    placeBanner();  // no banner while locked
}

void AppWindow::updatePalette() {
    QLineEdit* box = titleBar_->searchBox();
    if (stack_->currentWidget() != vaultScreen_ || !box->hasFocus()) {
        palette_->close();
        return;
    }
    // Under the search box, at least 480 px wide, centred on it.
    const int width = std::max(480, box->width());
    const QPoint below = box->mapTo(palette_->parentWidget(), QPoint(box->width() / 2, box->height() + 8));
    palette_->place(QPoint(below.x() - width / 2, below.y()), width);
    palette_->showEntries(vaultScreen_->paletteEntries(box->text()), "No credentials or actions match.");
}

bool AppWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == titleBar_->searchBox()) {
        switch (event->type()) {
        case QEvent::FocusIn:
            updatePalette();
            break;
        case QEvent::FocusOut:
            palette_->close();  // clicking a palette line keeps the focus here (rows take none)
            break;
        case QEvent::KeyPress:
            if (palette_->handleKey(static_cast<QKeyEvent*>(event))) {
                return true;
            }
            break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void AppWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (palette_ != nullptr && palette_->isVisible()) {
        updatePalette();
    }
}

void AppWindow::onCopyRequested(const QString& text, bool sensitive, const QString& what) {
    clipboard_->copy(text, sensitive);
    if (!sensitive) {
        toast_->showMessage(what + " copied.");
    }
}

void AppWindow::toggleMaximized() {
    if (isMaximized()) {
        showNormal();
    } else {
        showMaximized();
    }
}

void AppWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::WindowStateChange) {
        titleBar_->setMaximized(isMaximized());
    }
    QMainWindow::changeEvent(event);
}

// --- Windows frame integration ---
//
// Qt's frameless flag removes the window's frame *styles*, and without them Windows offers
// no snapping (drag to edges, Win+arrows, snap layouts). So on first show we:
//   1. give the window the normal frame styles back (WS_OVERLAPPEDWINDOW),
//   2. answer WM_NCCALCSIZE with "all of the window is content", so Windows draws no frame,
//   3. answer WM_NCHITTEST with what is under the mouse (an edge, the title bar's empty
//      space, the maximize button, or content), so Windows does moving, resizing,
//      snapping, double-click-to-maximize and the snap-layouts menu itself.

void AppWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
#ifdef Q_OS_WIN
    if (!nativeFrameReady_) {
        nativeFrameReady_ = true;
        const auto hwnd = reinterpret_cast<HWND>(winId());  // the native window handle

        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        style &= ~static_cast<LONG_PTR>(WS_POPUP);
        style |= WS_OVERLAPPEDWINDOW;  // caption, resizable frame, minimize and maximize boxes
        SetWindowLongPtrW(hwnd, GWL_STYLE, style);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

        requestRoundedCorners(this);  // Windows 11 rounded corners (square when maximized or snapped)
    }
#endif
}

bool AppWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    if (eventType != "windows_generic_MSG") {
        return QMainWindow::nativeEvent(eventType, message, result);
    }
    MSG* msg = static_cast<MSG*>(message);

    switch (msg->message) {
    case WM_NCCALCSIZE:
        if (msg->wParam == TRUE) {
            // Leave the whole window as content. When maximized, Windows makes the window a bit
            // larger than the screen (to hide the frame), so shrink the content to the work area.
            if (IsZoomed(msg->hwnd)) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
                MONITORINFO monitor{};
                monitor.cbSize = sizeof(monitor);
                if (GetMonitorInfoW(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                    params->rgrc[0] = monitor.rcWork;
                }
            }
            *result = 0;
            return true;
        }
        break;

    case WM_NCHITTEST: {
        // The mouse position arrives in physical screen pixels.
        POINT point{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(msg->hwnd, &point);
        RECT client{};
        GetClientRect(msg->hwnd, &client);  // always starts at 0,0

        LRESULT hit = HTCLIENT;
        if (!IsZoomed(msg->hwnd)) {
            // Edges: as wide as Windows' own resize border for this monitor's scaling
            // (about 8 px at 100%). Corners: twice that, so diagonal resizing is easy to hit.
            const UINT dpi = GetDpiForWindow(msg->hwnd);
            const int edge = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi)
                             + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            const int corner = edge * 2;
            const bool left = point.x < edge;
            const bool right = point.x >= client.right - edge;
            const bool top = point.y < edge;
            const bool bottom = point.y >= client.bottom - edge;
            const bool leftCorner = point.x < corner;
            const bool rightCorner = point.x >= client.right - corner;
            const bool topCorner = point.y < corner;
            const bool bottomCorner = point.y >= client.bottom - corner;
            if ((top && leftCorner) || (left && topCorner)) hit = HTTOPLEFT;
            else if ((top && rightCorner) || (right && topCorner)) hit = HTTOPRIGHT;
            else if ((bottom && leftCorner) || (left && bottomCorner)) hit = HTBOTTOMLEFT;
            else if ((bottom && rightCorner) || (right && bottomCorner)) hit = HTBOTTOMRIGHT;
            else if (left) hit = HTLEFT;
            else if (right) hit = HTRIGHT;
            else if (top) hit = HTTOP;
            else if (bottom) hit = HTBOTTOM;
        }
        // The title bar works in layout pixels (physical pixels / display scale).
        const qreal ratio = devicePixelRatioF();
        const QPoint pos(qRound(point.x / ratio), qRound(point.y / ratio));
        if (hit == HTCLIENT) {
            const QPoint inBar = titleBar_->mapFrom(this, pos);
            if (titleBar_->rect().contains(inBar)) {
                switch (titleBar_->hitTest(inBar)) {
                case TitleBar::Hit::Caption: hit = HTCAPTION; break;
                case TitleBar::Hit::MaximizeButton: hit = HTMAXBUTTON; break;
                case TitleBar::Hit::Content: break;
                }
            }
        }
        titleBar_->setMaximizeHovered(hit == HTMAXBUTTON);
        *result = hit;
        return true;
    }

    // The maximize button is "Windows' maximize button" now (that's what shows the snap-layouts
    // menu), so its clicks arrive as non-client messages instead of normal Qt clicks.
    case WM_NCMOUSEMOVE: {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE | TME_NONCLIENT;  // ask for WM_NCMOUSELEAVE
        track.hwndTrack = msg->hwnd;
        TrackMouseEvent(&track);
        break;
    }
    case WM_NCMOUSELEAVE:
        titleBar_->setMaximizeHovered(false);
        break;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (msg->wParam == HTMAXBUTTON) {
            *result = 0;  // handled: stop Windows drawing its own classic button
            return true;
        }
        break;
    case WM_NCLBUTTONUP:
        if (msg->wParam == HTMAXBUTTON) {
            toggleMaximized();
            *result = 0;
            return true;
        }
        break;
    default:
        break;
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

}  // namespace vault::ui
