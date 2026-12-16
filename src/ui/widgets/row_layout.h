#pragma once

class QAbstractButton;
class QHBoxLayout;
class QLabel;
class QString;

namespace vault::ui {

// The parts of a row built by buildRow().
struct RowParts {
    QLabel* icon = nullptr;
    QLabel* text = nullptr;
    QHBoxLayout* layout = nullptr;  // add a right-hand widget with layout->addWidget(w, 0, Qt::AlignVCenter)
};

// Turns `button` into a row: [icon] [text] ........ [right-hand widgets].
// Used by every sidebar row and the Lock Vault button, so they all line up.
// The labels let clicks through to the button. The caller sets the icon's pixmap.
RowParts buildRow(QAbstractButton* button, const QString& text, int leftMargin = 12);

}  // namespace vault::ui
