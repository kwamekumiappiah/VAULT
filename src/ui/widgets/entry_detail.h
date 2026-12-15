#pragma once

#include <QWidget>

#include "core/entry.h"

class QLabel;
class QStackedWidget;

namespace vault::ui {

// Read-only view of one entry. Never displays or keeps the password text:
// it shows a fixed mask. Reveal/copy arrive in M7.
class EntryDetail : public QWidget {
    Q_OBJECT

public:
    explicit EntryDetail(QWidget* parent = nullptr);

    void showEntry(const core::Entry& entry, const QString& categoryName);
    void clear();  // empties every field and shows the "select an item" message

private:
    QStackedWidget* stack_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    QWidget* content_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* category_ = nullptr;
    QLabel* username_ = nullptr;
    QLabel* password_ = nullptr;
    QLabel* url_ = nullptr;
    QLabel* notes_ = nullptr;
};

}  // namespace vault::ui
