#pragma once

#include <QLabel>
#include <QString>

namespace vault::ui {

// A square label showing an item's picture (W2): its website's icon if VAULT has one, else its
// monogram (paintEntryIcon). It redraws itself when icons arrive, fade in or are switched off.
class EntryIconLabel : public QLabel {
public:
    EntryIconLabel(int side, QWidget* parent);

    void setEntry(const QString& title, const QString& website);
    // Forgets the item (locking): shows nothing.
    void clearEntry();

private:
    void render();

    int side_;
    QString title_;
    QString website_;
    bool hasEntry_ = false;
};

}  // namespace vault::ui
