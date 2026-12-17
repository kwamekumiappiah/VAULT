#pragma once

#include <QPushButton>
#include <QString>
#include <QWidget>
#include <array>

class QHBoxLayout;
class QLabel;
class QScrollArea;
class QToolButton;

namespace vault::ui {

// One filter chip, like Gmail's: "Tags ▾" while off; "Tags: Streaming +1  ×" while on (blue,
// with its value and an × that removes it). A plain on/off chip ("★ Favorites") has no ▾.
class FilterChip : public QPushButton {
    Q_OBJECT

public:
    FilterChip(const QString& name, const QString& iconName, bool dropdown, QWidget* parent = nullptr);

    // On: shows `value` after the name ("Tags: Streaming +1") and the ×. Off: the name and ▾.
    void setState(bool on, const QString& value = {});
    [[nodiscard]] bool isOn() const { return on_; }

    // Its natural size from its parts (a button with a layout inside would report only its own
    // empty text): the chips row never squeezes a chip, it scrolls instead.
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

signals:
    void cleared();  // the × was clicked

private:
    QString name_;
    QString iconName_;
    bool dropdown_ = false;
    bool on_ = false;
    QLabel* icon_ = nullptr;
    QLabel* text_ = nullptr;
    QLabel* chevron_ = nullptr;
    QToolButton* clear_ = nullptr;
};

// The row of filter chips under the list's search box. Always there; when the chips don't fit,
// the row scrolls sideways (mouse wheel, or the arrows that appear at its ends). The chips only
// show and edit the search text: VaultScreen reads and writes it (see filterChipClicked).
class FilterBar : public QWidget {
    Q_OBJECT

public:
    enum Chip { Category, Tags, Favorites, Missing, Updated, SearchIn, ChipCount };

    explicit FilterBar(QWidget* parent = nullptr);

    [[nodiscard]] FilterChip* chip(Chip which) const { return chips_[which]; }
    void setClearAllVisible(bool visible);

signals:
    void chipClicked(vault::ui::FilterBar::Chip which);
    void chipCleared(vault::ui::FilterBar::Chip which);
    void clearAllClicked();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    // The arrows show only where there is more to scroll to, and the chips row ends before
    // them (no chip peeks out around an arrow).
    void updateArrows();
    bool arranging_ = false;

    std::array<FilterChip*, ChipCount> chips_{};
    QPushButton* clearAll_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QToolButton* left_ = nullptr;
    QToolButton* right_ = nullptr;
};

}  // namespace vault::ui
