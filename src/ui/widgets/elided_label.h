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
    // Off for secrets (a revealed password): shortened with "...", but never shown in a tooltip.
    void setShowsFullTextTip(bool shows) { showsTip_ = shows; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        painter.setFont(font());
        const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width());
        painter.drawText(contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, shown);
        tipOn_->setToolTip(shown == text() || !showsTip_ ? QString() : text());
    }

private:
    QWidget* tipOn_;
    bool showsTip_ = true;
};

}  // namespace vault::ui
