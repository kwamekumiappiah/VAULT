#pragma once

#include <QWidget>

#include "core/entry.h"

class QLabel;
class QPropertyAnimation;
class QPushButton;
class QStackedWidget;

namespace vault::ui {

class CountdownBar;

// View of one entry with copy and show/hide buttons. It never fetches or keeps the
// password itself: it shows a mask until revealPassword() is called, and hides it
// again after 30 seconds (a small bar shows the time left), on hidePassword() or on clear().
class EntryDetail : public QWidget {
    Q_OBJECT

public:
    explicit EntryDetail(QWidget* parent = nullptr);

    void showEntry(const core::Entry& entry, const QString& categoryName);
    void clear();  // empties every field, hides a revealed password, shows "select an item"

    void revealPassword(const QString& password);  // shows it for 30 s, then hides it again
    void hidePassword();

signals:
    void copyUsernameRequested();
    void copyPasswordRequested();
    void copyUrlRequested();
    void revealPasswordRequested();

private:
    void resetCopyButtons();

    QStackedWidget* stack_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    QWidget* content_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* category_ = nullptr;
    QLabel* username_ = nullptr;
    QLabel* password_ = nullptr;
    QLabel* url_ = nullptr;
    QLabel* notes_ = nullptr;

    QPushButton* copyUsername_ = nullptr;
    QPushButton* copyPassword_ = nullptr;
    QPushButton* showPassword_ = nullptr;
    QPushButton* copyUrl_ = nullptr;

    CountdownBar* revealBar_ = nullptr;              // time left before the password hides
    QPropertyAnimation* revealAnimation_ = nullptr;  // drains revealBar_; hides when finished
    bool hasPassword_ = false;
    bool revealed_ = false;
};

}  // namespace vault::ui
