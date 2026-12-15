#include "ui/screens/vault_screen.h"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace vault::ui {

VaultScreen::VaultScreen(QWidget* parent) : QWidget(parent) {
    auto* title = new QLabel("Vault", this);
    title->setObjectName("screenTitle");
    title->setAlignment(Qt::AlignCenter);

    auto* placeholder = new QLabel("Placeholder: the sidebar, list and detail panel arrive in M6.", this);
    placeholder->setObjectName("hint");
    placeholder->setAlignment(Qt::AlignCenter);

    auto* lockButton = new QPushButton("Lock", this);

    auto* layout = new QVBoxLayout(this);
    layout->addStretch();
    layout->addWidget(title);
    layout->addWidget(placeholder);
    layout->addSpacing(16);
    layout->addWidget(lockButton, 0, Qt::AlignHCenter);
    layout->addStretch();

    connect(lockButton, &QPushButton::clicked, this, &VaultScreen::lockRequested);
}

void VaultScreen::clearSensitiveData() {
    // Intentionally empty in M5: this screen holds no entry data yet.
}

}  // namespace vault::ui
