#pragma once

#include <QMainWindow>

class QLabel;
class QPushButton;

// TEMPORARY DEMO (Milestone 3): a label and a button to learn signals and slots.
// Replace this with the real VAULT UI in a later milestone.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    void onDemoButtonClicked();

private:
    QLabel* titleLabel_ = nullptr;
    QPushButton* demoButton_ = nullptr;
    int clickCount_ = 0;
};
