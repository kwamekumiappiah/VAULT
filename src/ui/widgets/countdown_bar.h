#pragma once

#include <QColor>
#include <QWidget>

namespace vault::ui {

// A thin rounded bar whose blue fill shows the fraction of time left (1.0 = full, 0.0 = empty).
// Drawn by hand with antialiasing, so it moves by fractions of a pixel and the fill stays
// rounded even when only a sliver is left. `fraction` is a Qt property so it can be animated.
class CountdownBar : public QWidget {
    Q_OBJECT
    Q_PROPERTY(qreal fraction READ fraction WRITE setFraction)

public:
    explicit CountdownBar(QWidget* parent = nullptr);

    qreal fraction() const { return fraction_; }
    void setFraction(qreal fraction);  // clamped to 0..1; repaints
    void setFillColor(const QColor& colour);  // default: the palette's color-primary blue

    QSize sizeHint() const override { return {160, 6}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    qreal fraction_ = 1.0;
    QColor fill_;
};

}  // namespace vault::ui
