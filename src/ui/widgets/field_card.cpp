#include "ui/widgets/field_card.h"

#include <QColor>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/widgets/elided_label.h"

namespace vault::ui {

namespace {
constexpr int kFieldIcon = 18;
}  // namespace

FieldCard makeFieldCard(const char* iconName, const QString& caption, QWidget* parent) {
    FieldCard card;
    card.frame = new QFrame(parent);
    card.frame->setObjectName("fieldCard");
    auto* iconLabel = new QLabel(card.frame);
    iconLabel->setPixmap(iconPixmap(iconName, QColor(palette::kTextSecondary), kFieldIcon));
    iconLabel->setFixedWidth(kFieldIcon + 6);
    auto* captionLabel = new QLabel(caption, card.frame);
    captionLabel->setObjectName("fieldName");
    card.values = new QVBoxLayout;
    card.values->setSpacing(3);
    card.values->addWidget(captionLabel);
    card.buttons = new QHBoxLayout;
    card.buttons->setSpacing(4);
    auto* row = new QHBoxLayout(card.frame);
    row->setContentsMargins(14, 10, 10, 10);
    row->setSpacing(12);
    row->addWidget(iconLabel, 0, Qt::AlignVCenter);
    row->addLayout(card.values, 1);
    row->addLayout(card.buttons);
    return card;
}

ElidedLabel* makeValue(QWidget* parent, const char* objectName) {
    auto* label = new ElidedLabel(QString(), parent);
    label->setObjectName(objectName);
    return label;
}

QString formatTime(std::int64_t seconds) {
    if (seconds <= 0) {
        return QStringLiteral("Never");
    }
    const QDateTime when = QDateTime::fromSecsSinceEpoch(seconds);
    return QStringLiteral("%1, %2").arg(when.toString(QStringLiteral("MMM d, yyyy")),
                                        QLocale::system().toString(when.time(), QLocale::ShortFormat));
}

}  // namespace vault::ui
