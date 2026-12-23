#include "ui/master_input.h"

#include <QByteArray>
#include <QFont>
#include <QLineEdit>
#include <QString>
#include <QVariantAnimation>
#include <QWidget>

#include "ui/motion.h"

namespace vault::ui {

namespace {

constexpr qreal kMaskSpacing = 4.0;  // px between the dots of a hidden password, as in the editor

void updateDotSpacing(QLineEdit* box) {
    const bool dots = box->echoMode() == QLineEdit::Password && !box->text().isEmpty();
    QFont font = box->font();
    if (font.letterSpacing() != (dots ? kMaskSpacing : 0.0)) {
        font.setLetterSpacing(QFont::AbsoluteSpacing, dots ? kMaskSpacing : 0.0);
        box->setFont(font);
    }
}

// Writes zeros through a volatile pointer, so the compiler can't skip it as "unused".
void zero(void* data, std::size_t size) {
    auto* bytes = static_cast<volatile unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        bytes[i] = 0;
    }
}

void wipe(QString& text) {
    if (!text.isEmpty()) {
        zero(text.data(), static_cast<std::size_t>(text.size()) * sizeof(QChar));  // data() detaches: our copy only
    }
    text.clear();
}

void wipe(QByteArray& bytes) {
    if (!bytes.isEmpty()) {
        zero(bytes.data(), static_cast<std::size_t>(bytes.size()));
    }
    bytes.clear();
}

}  // namespace

std::string masterPasswordBytes(const QLineEdit* box) {
    QString text = box->text();
    QString normalized = text.normalized(QString::NormalizationForm_C);
    QByteArray utf8 = normalized.toUtf8();
    std::string result(utf8.constData(), static_cast<std::size_t>(utf8.size()));
    wipe(utf8);
    wipe(normalized);
    wipe(text);
    return result;
}

std::string takeMasterPassword(QLineEdit* box) {
    std::string result = masterPasswordBytes(box);
    box->clear();
    return result;
}

void spaceOutDots(QLineEdit* box) {
    if (!box->property("dotsSpaced").toBool()) {  // follow the typing (once per box)
        box->setProperty("dotsSpaced", true);
        QObject::connect(box, &QLineEdit::textChanged, box, [box] { updateDotSpacing(box); });
    }
    updateDotSpacing(box);
}

void shakeWidget(QWidget* widget) {
    if (!motion::enabled()) {
        return;
    }
    // One shake at a time. A second one started mid-shake would take the shifted position as its
    // resting place, so repeated presses (e.g. Esc) would walk the widget off to the side.
    if (widget->property("shaking").toBool()) {
        return;
    }
    widget->setProperty("shaking", true);
    const int baseX = widget->x();
    auto* animation = new QVariantAnimation(widget);
    animation->setDuration(motion::kEmphasis);
    animation->setStartValue(0);
    animation->setKeyValueAt(0.15, 8);
    animation->setKeyValueAt(0.35, -8);
    animation->setKeyValueAt(0.55, 5);
    animation->setKeyValueAt(0.75, -3);
    animation->setEndValue(0);
    QObject::connect(animation, &QVariantAnimation::valueChanged, widget,
                     [widget, baseX](const QVariant& offset) { widget->move(baseX + offset.toInt(), widget->y()); });
    QObject::connect(animation, &QVariantAnimation::finished, widget, [widget, baseX] {
        widget->move(baseX, widget->y());  // exactly back where it was
        widget->setProperty("shaking", false);
    });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

}  // namespace vault::ui
