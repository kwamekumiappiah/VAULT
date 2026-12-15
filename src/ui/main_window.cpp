#include "ui/main_window.h"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

// TEMPORARY DEMO (Milestone 3): see main_window.h.
MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    titleLabel_ = new QLabel("VAULT: signals and slots demo", central);
    demoButton_ = new QPushButton("Click me", central);

    layout->addWidget(titleLabel_);
    layout->addWidget(demoButton_);
    setCentralWidget(central);

    setWindowTitle("VAULT");
    resize(400, 150);

    connect(demoButton_, &QPushButton::clicked,
            this, &MainWindow::onDemoButtonClicked);
}

void MainWindow::onDemoButtonClicked()
{
    ++clickCount_;
    titleLabel_->setText(QString("Button clicked %1 time(s)").arg(clickCount_));
}
