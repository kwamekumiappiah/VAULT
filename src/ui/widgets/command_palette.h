#pragma once

#include <QFrame>
#include <QList>
#include <QString>
#include <functional>
#include <vector>

class QKeyEvent;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QVariantAnimation;

namespace vault::ui {

// One line of the command palette: an item of the vault or an action.
struct PaletteEntry {
    enum class Kind { Item, Action };
    Kind kind = Kind::Action;
    QString title;          // rich text is NOT used: plain text, highlighted by `marks`
    QList<QPoint> marks;    // letters to highlight in `title`: QPoint(first, count)
    QString detail;         // second line (an item's website) or a shortcut hint ("Ctrl+N")
    QString note;           // "Found in notes" etc.: where it matched, never what it found
    QString icon;           // Lucide icon name for actions; items show their monogram
    QString website;        // an item's Website field, for its icon (W2)
    QString group;          // the heading over it (S2); "" = "Credentials" or "Actions" by kind
    QString subtitle;       // an action's second line (a setting's page, a page's description)
    std::function<void()> run;  // what choosing it does
};

// The Ctrl+K command palette: floats under the top search box while it has the focus and
// lists the best matching items, then actions (New item, Lock, Go to ...). The search box
// keeps the keyboard focus: AppWindow passes its keys here (Up/Down/Enter/Esc).
// Holds vault titles while open, so it is emptied on lock (clear()).
class CommandPalette : public QFrame {
    Q_OBJECT

public:
    explicit CommandPalette(QWidget* parent);

    // Shows these lines (rebuilt; the first is highlighted) and opens if closed.
    // `emptyText` is shown when there are none.
    void showEntries(std::vector<PaletteEntry> entries, const QString& emptyText);
    // Places it with its top-left at `topLeft` (parent's coordinates), `width` wide.
    void place(const QPoint& topLeft, int width);
    void close();  // hides it (keeps nothing it shows: rows are deleted)
    void clear() { close(); }

    // Up/Down/PageUp/PageDown/Enter/Esc from the search box. Returns true if handled.
    bool handleKey(QKeyEvent* event);

signals:
    void closeRequested();  // Esc, or a line was chosen: the search box is cleared

private:
    void setCurrent(int index);
    void choose(int index);
    void removeRows();

    QScrollArea* scroll_ = nullptr;
    QWidget* rowsHost_ = nullptr;
    QVBoxLayout* rows_ = nullptr;
    std::vector<PaletteEntry> entries_;
    QList<QPushButton*> buttons_;  // one per entry, same order
    int current_ = -1;
    QPoint restingTopLeft_;
    QVariantAnimation* opening_ = nullptr;  // fades in and drops a few pixels
};

}  // namespace vault::ui
