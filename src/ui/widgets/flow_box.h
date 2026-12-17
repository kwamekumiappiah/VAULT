#pragma once

#include <QResizeEvent>
#include <QVector>
#include <QWidget>
#include <algorithm>

namespace vault::ui {

// Lays its children out left to right and wraps them, like words on a line.
class FlowBox : public QWidget {
public:
    // `gap`: px between children, across and down; `centred`: each line is centred.
    explicit FlowBox(QWidget* parent, int gap = 6, bool centred = false)
        : QWidget(parent), gap_(gap), centred_(centred) {}
    void add(QWidget* child) {
        child->setParent(this);
        children_.push_back(child);
        arrange();
    }
    // Removes (and deletes) every child.
    void clear() {
        for (QWidget* child : children_) {
            child->hide();
            child->deleteLater();
        }
        children_.clear();
        arrange();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        arrange();
    }

private:
    void arrange() {
        int x = 0;
        int y = 0;
        int lineHeight = 0;
        QVector<QWidget*> line;  // the children on the current line, to centre it
        const auto finishLine = [&] {
            if (centred_ && !line.isEmpty()) {
                const int shift = std::max(0, (width() - (x - gap_)) / 2);
                for (QWidget* child : line) {
                    child->move(child->x() + shift, child->y());
                }
            }
            line.clear();
        };
        for (QWidget* child : children_) {
            const QSize size = child->sizeHint().expandedTo(child->minimumSize());  // a fixed height counts
            if (x > 0 && x + size.width() > width()) {
                finishLine();
                x = 0;
                y += lineHeight + gap_;
                lineHeight = 0;
            }
            child->setGeometry(x, y, std::min(size.width(), width()), size.height());
            line.push_back(child);
            x += size.width() + gap_;
            lineHeight = std::max(lineHeight, size.height());
        }
        finishLine();
        const int needed = y + lineHeight;
        if (minimumHeight() != needed) {
            setMinimumHeight(needed);  // asks the layout for room for every line
        }
    }

    QVector<QWidget*> children_;
    int gap_;
    bool centred_;
};

}  // namespace vault::ui
