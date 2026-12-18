#pragma once

#include <QWidget>

#include <optional>
#include <vector>

#include "core/entry.h"

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace vault::ui {

// Shown in the details card while two or more credentials are selected (X1): how many, which
// ones, and what to do with all of them: move to a category, add to or remove from Favorites,
// delete, or clear the selection. It only displays; the vault screen does the work.
class SelectionPanel : public QWidget {
    Q_OBJECT

public:
    explicit SelectionPanel(QWidget* parent = nullptr);

    // `selected`: the chosen credentials, in the list's order. `categories`: for Move to.
    void setSelection(const std::vector<const core::Entry*>& selected, const std::vector<core::Category>& categories);
    void clear();  // on lock: no titles left behind

signals:
    void moveRequested(std::optional<std::int64_t> category);  // empty = Uncategorized
    void favoriteRequested(bool favorite);
    void deleteRequested();
    void clearRequested();

private:
    QLabel* heading_ = nullptr;
    QPushButton* move_ = nullptr;
    QPushButton* favorite_ = nullptr;
    QPushButton* delete_ = nullptr;
    QWidget* rows_ = nullptr;
    QVBoxLayout* rowsLayout_ = nullptr;
    bool allFavorite_ = false;
    std::vector<core::Category> categories_;
    std::vector<std::optional<std::int64_t>> shared_;  // a category all of them are already in
};

}  // namespace vault::ui
