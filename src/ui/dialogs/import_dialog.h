#pragma once

#include <cstddef>
#include <vector>

#include <QString>

#include "core/entry.h"
#include "core/transfer.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QPushButton;
class QWidget;

namespace vault::ui {
class ToggleSwitch;
}

namespace vault::ui {

// Settings -> Import Data, after a CSV file was read (B2): a preview before anything is saved.
// It shows who wrote the file, how many items will be added, the ones already in the vault
// (skipped unless "Import them anyway" is on), the folders that become categories, the rows
// that can't be imported (with the reason, never the value) and the first few items (title,
// username, website; never a password). Import is the blue button; Cancel is the default.
class ImportDialog : public VaultDialog {
    Q_OBJECT

public:
    // `file`: as read and marked (transfer::read_import, mark_duplicates). Only read, never kept.
    ImportDialog(const core::transfer::ImportFile& file, const std::vector<core::Category>& categories,
                 const QString& fileName, QWidget* parent);

    [[nodiscard]] bool includeDuplicates() const;

protected:
    void showEvent(QShowEvent* event) override;

private:
    void update();

    std::size_t fresh_ = 0;       // not duplicates
    std::size_t duplicates_ = 0;
    ToggleSwitch* anyway_ = nullptr;
    QLabel* addLine_ = nullptr;
    QPushButton* importButton_ = nullptr;
    QWidget* preview_ = nullptr;
    bool faded_ = false;
};

}  // namespace vault::ui
