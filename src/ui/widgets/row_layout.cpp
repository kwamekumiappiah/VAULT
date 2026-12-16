#include "ui/widgets/row_layout.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QLabel>

namespace vault::ui {

RowParts buildRow(QAbstractButton* button, const QString& text, int leftMargin) {
    RowParts parts;
    parts.icon = new QLabel(button);
    parts.text = new QLabel(text, button);
    for (QLabel* label : {parts.icon, parts.text}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);  // clicks go to the button
    }

    parts.layout = new QHBoxLayout(button);
    parts.layout->setContentsMargins(leftMargin, 0, 10, 0);
    parts.layout->setSpacing(12);
    parts.layout->addWidget(parts.icon);
    parts.layout->addWidget(parts.text);
    parts.layout->addStretch();
    return parts;
}

}  // namespace vault::ui
