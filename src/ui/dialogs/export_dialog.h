#pragma once

#include <cstddef>
#include <functional>
#include <string>

#include <QString>

#include "core/vault_session.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {
class ToggleSwitch;
}

namespace vault::ui {

// Settings -> Export Vault (B2). Exporting writes every password UNENCRYPTED to a CSV file, so the
// dialog says so plainly, and the Export button (red) needs both the master password and the
// "I understand" box. Cancel is the default. A wrong password shakes the box; nothing is written.
class ExportDialog : public VaultDialog {
    Q_OBJECT

public:
    // export(master password, exported): writes the file (VaultSession::export_csv).
    using ExportFn = std::function<core::session::Status(const std::string& masterPassword, std::size_t& exported)>;

    ExportDialog(ExportFn exportFn, const QString& fileName, std::size_t items, QWidget* parent);
    ~ExportDialog() override;

    [[nodiscard]] std::size_t exported() const { return exported_; }

private:
    void update();
    void submit();

    ExportFn export_;
    QLineEdit* password_ = nullptr;
    ToggleSwitch* understand_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* exportButton_ = nullptr;
    std::size_t exported_ = 0;
};

}  // namespace vault::ui
