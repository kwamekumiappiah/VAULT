#pragma once

#include <QString>
#include <cstdint>

class QFrame;
class QHBoxLayout;
class QVBoxLayout;
class QWidget;

namespace vault::ui {

class ElidedLabel;

// One card of the detail panel (Details, Security and Activity tabs):
//   [icon]  Caption         [buttons]
//           value
struct FieldCard {
    QFrame* frame = nullptr;
    QVBoxLayout* values = nullptr;   // add the value widget(s) here
    QHBoxLayout* buttons = nullptr;  // add the action buttons here
};
FieldCard makeFieldCard(const char* iconName, const QString& caption, QWidget* parent);

// A value that may be long: it takes the room it gets and never widens the panel. One line; a
// value too long for the card ends in "..." (hover for the whole of it).
ElidedLabel* makeValue(QWidget* parent, const char* objectName = "fieldValue");

// "Nov 30, 2026, 6:14 PM": the date as in the design, the time in the PC's own clock format.
// "Never" for 0.
QString formatTime(std::int64_t seconds);

}  // namespace vault::ui
