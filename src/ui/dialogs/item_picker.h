#pragma once

#include <QString>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "ui/dialogs/dialog_frame.h"
#include "ui/widgets/command_palette.h"

class QLineEdit;

namespace vault::ui {

// One item the picker can offer: how it looks (a palette line; its `run` is ignored) and its id.
struct PickerItem {
    PaletteEntry line;
    std::int64_t id = 0;
};

// "Choose an item": a search box over a list that looks like the Ctrl+K palette (the same rows,
// ranked by the vault's search). Up/Down and Enter, or a click, choose; Esc or Cancel closes.
// Used by the generator's "Update an existing item". It holds item titles only while open.
class ItemPicker : public VaultDialog {
public:
    using Source = std::function<std::vector<PickerItem>(const QString& typed)>;

    ItemPicker(const QString& heading, const QString& message, Source source, QWidget* parent);

    std::optional<std::int64_t> chosenId() const { return chosen_; }

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refresh();

    Source source_;
    QLineEdit* search_ = nullptr;
    QWidget* listArea_ = nullptr;   // where the list floats (the palette places itself)
    CommandPalette* list_ = nullptr;
    std::optional<std::int64_t> chosen_;
};

}  // namespace vault::ui
