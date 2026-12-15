#pragma once

#include <QWidget>

namespace vault::ui {

// Placeholder for the 3-pane vault (M6).
class VaultScreen : public QWidget {
    Q_OBJECT

public:
    explicit VaultScreen(QWidget* parent = nullptr);

    // Clear-on-lock rule: removes all entry data from this screen's widgets.
    // Nothing to clear yet; M6 fills this in (list model, detail panel, search box).
    void clearSensitiveData();

signals:
    void lockRequested();
};

}  // namespace vault::ui
