#pragma once

#include <QLabel>
#include <QPainter>

namespace vault::ui {

// A one-line label that ends in "..." when it does not fit, with the full text as a tooltip.
// `tipOn`: the widget that shows the tooltip (e.g. the row the label sits in, when the label
// lets the mouse through to it); by default the label itself.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString& text, QWidget* parent, QWidget* tipOn = nullptr)
        : QLabel(text, parent), tipOn_(tipOn != nullptr ? tipOn : this) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }
    QSize minimumSizeHint() const override { return QSize(24, QLabel::minimumSizeHint().height()); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        painter.setFont(font());
        const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width());
        painter.drawText(contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, shown);
        tipOn_->setToolTip(shown == text() ? QString() : text());
    }

private:
    QWidget* tipOn_;
};

}  // namespace vault::ui
