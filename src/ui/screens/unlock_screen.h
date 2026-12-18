#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {

// TEMPORARY: placeholder unlock, no authentication. Removed in M16.
class UnlockScreen : public QWidget {
    Q_OBJECT

public:
    explicit UnlockScreen(QWidget* parent = nullptr);

    // Clears the field and puts the cursor in it. Called every time the screen is shown.
    void reset();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void unlockRequested();

private slots:
    void onUnlockClicked();

private:
    QLineEdit* passwordEdit_ = nullptr;
    QPushButton* unlockButton_ = nullptr;
    QLabel* capsNote_ = nullptr;
};

}  // namespace vault::ui
