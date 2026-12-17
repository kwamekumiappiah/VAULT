#pragma once

#include <QFrame>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <vector>

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QVariantAnimation;

namespace vault::ui {

// One choice in a filter dropdown.
struct FilterOption {
    QString value;    // what the chip writes into the search text, e.g. a tag's name or "password"
    QString label;    // what the row shows
    QString icon;     // a Lucide icon name, or empty for none
    int count = -1;   // items that have it; -1 = no count shown
    bool checked = false;
};

// The panel a filter chip opens, like Gmail's "From ▾": a box to narrow the choices down
// (optional) and one tick row per choice, with its count. Every tick applies straight away
// (changed()); the panel stays open until you click elsewhere or press Esc. It is a child of
// the window, drawn over everything (no extra native window), and fades in while dropping a
// few pixels into place.
class FilterDropdown : public QFrame {
    Q_OBJECT

public:
    explicit FilterDropdown(QWidget* window);

    // Opens under `anchor` (a chip). `emptyText` is shown when there are no choices at all.
    // `single`: at most one choice is ticked (ticking one unticks the others; ticking the ticked
    // one again leaves none), shown with round ticks.
    void open(QWidget* anchor, const QString& heading, std::vector<FilterOption> options, bool searchable,
              const QString& emptyText, bool single = false);
    void dismiss();  // closes it (nothing changes)
    [[nodiscard]] QWidget* anchor() const { return isVisible() ? anchor_.data() : nullptr; }

signals:
    void changed(const QStringList& checkedValues);  // after every tick, in the options' order

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void rebuildRows();
    void narrowRows();             // hides the rows the narrow box doesn't match
    void toggle(std::size_t index);
    void showTick(std::size_t index);  // the row's tick follows options_[index].checked
    void setCurrent(int visibleIndex);  // keyboard highlight; -1 = none
    void place();
    [[nodiscard]] std::vector<std::size_t> visibleRows() const;

    QLabel* heading_ = nullptr;
    QLineEdit* narrow_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QWidget* rowsHost_ = nullptr;
    QVBoxLayout* rows_ = nullptr;
    QLabel* empty_ = nullptr;
    QVariantAnimation* opening_ = nullptr;
    std::vector<FilterOption> options_;
    std::vector<QPushButton*> rowButtons_;  // one per option
    int current_ = -1;                      // index into visibleRows()
    QString emptyText_;
    bool single_ = false;
    QPointer<QWidget> anchor_;
    int targetY_ = 0;
};

}  // namespace vault::ui
