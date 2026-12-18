#include "ui/master_input.h"

#include <QByteArray>
#include <QLineEdit>
#include <QString>
#include <QVariantAnimation>
#include <QWidget>

#include "ui/motion.h"

namespace vault::ui {

namespace {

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

void shakeWidget(QWidget* widget) {
    if (!motion::enabled()) {
        return;
    }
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
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

}  // namespace vault::ui
