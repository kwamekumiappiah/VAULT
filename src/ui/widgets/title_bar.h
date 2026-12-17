#pragma once

#include <QWidget>

class QLineEdit;
class QToolButton;

namespace vault::ui {

// The top bar of VAULT's frameless window: vault search in the middle and
// minimize / maximize / close on the right. Moving, snapping and double-click-to-maximize
// are done by Windows: AppWindow asks hitTest() what is under the mouse.
class TitleBar : public QWidget {
    Q_OBJECT

public:
    enum class Hit { Content, Caption, MaximizeButton };

    TitleBar(QWidget* window, QWidget* parent);

    // What is at `pos` (in this bar's coordinates): empty space (Caption, drags the window),
    // the maximize button, or a control such as the search box.
    Hit hitTest(const QPoint& pos) const;

    void setSearchEnabled(bool enabled);

    // Distance from the top of the bar to the top of the search box: the sidebar card
    // starts at the same height so their tops line up.
    static int contentTop();  // hidden and cleared while the vault is locked
    void focusSearch();
    QLineEdit* searchBox() const { return search_; }  // the command palette opens under it
    void clearSearch();                               // without signalling a change
    void setMaximized(bool maximized);    // swaps the maximize/restore icon
    void setMaximizeHovered(bool hovered);  // hover look, set by AppWindow (see hitTest)

signals:
    void searchTextChanged(const QString& text);
    void maximizeClicked();

private:
    QLineEdit* search_ = nullptr;
    QToolButton* maximizeButton_ = nullptr;
    bool maximizeHovered_ = false;
};

}  // namespace vault::ui
