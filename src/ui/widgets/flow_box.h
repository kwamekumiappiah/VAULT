#pragma once

#include <QResizeEvent>
#include <QVector>
#include <QWidget>
#include <algorithm>
#include <functional>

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
    // At most `lines` lines; children that don't fit are hidden, and `more` (e.g. a "+3 more"
    // pill) is shown at the end of the last line instead. `label` is told how many are hidden.
    void setMaxLines(int lines, QWidget* more, std::function<void(QWidget*, int)> label) {
        maxLines_ = lines;
        more_ = more;
        moreLabel_ = std::move(label);
        if (more_ != nullptr) {
            more_->setParent(this);
            more_->hide();
        }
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
        if (maxLines_ > 0) {
            arrangeLimited();
            return;
        }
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

    // Lines of children (by index) as they would wrap.
    QVector<QVector<int>> wrap(int from, int to) const {
        QVector<QVector<int>> lines(1);
        int x = 0;
        for (int i = from; i < to; ++i) {
            const int w = std::min(children_[i]->sizeHint().width(), width());
            if (x > 0 && x + w > width()) {
                lines.push_back({});
                x = 0;
            }
            lines.back().push_back(i);
            x += w + gap_;
        }
        return lines;
    }

    // Whether `more` fits at the end of the line of children `line`.
    bool moreFitsAfter(const QVector<int>& line) const {
        int x = 0;
        for (int i : line) {
            x += std::min(children_[i]->sizeHint().width(), width()) + gap_;
        }
        return x + more_->sizeHint().width() <= width();
    }

    // At most maxLines_ lines, the "more" widget included.
    void arrangeLimited() {
        const int count = static_cast<int>(children_.size());
        int shown = count;
        QVector<QVector<int>> lines = wrap(0, count);
        bool moreOnNewLine = false;
        if (lines.size() > maxLines_ && more_ != nullptr) {
            more_->ensurePolished();  // its stylesheet padding counts in its width
            // Drop children from the end until the rest, plus "+N more", fit in maxLines_ lines.
            for (shown = count - 1; shown > 0; --shown) {
                moreLabel_(more_, count - shown);
                lines = wrap(0, shown);
                moreOnNewLine = !moreFitsAfter(lines.back());
                if (lines.size() + (moreOnNewLine ? 1 : 0) <= maxLines_) {
                    break;
                }
            }
            lines = wrap(0, shown);
        }
        int y = 0;
        int lineHeight = 0;
        int x = 0;
        for (int l = 0; l < lines.size(); ++l) {
            if (l > 0) {
                y += lineHeight + gap_;
            }
            x = 0;
            lineHeight = 0;
            for (int i : lines[l]) {
                const QSize size = children_[i]->sizeHint().expandedTo(children_[i]->minimumSize());
                children_[i]->setGeometry(x, y, std::min(size.width(), width()), size.height());
                children_[i]->show();
                x += size.width() + gap_;
                lineHeight = std::max(lineHeight, size.height());
            }
        }
        for (int i = shown; i < count; ++i) {
            children_[i]->hide();
        }
        if (more_ != nullptr) {
            if (shown < count) {
                if (moreOnNewLine) {
                    y += lineHeight + gap_;
                    x = 0;
                }
                const QSize size = more_->sizeHint().expandedTo(more_->minimumSize());
                more_->setGeometry(x, y, size.width(), size.height());
                more_->show();
            } else {
                more_->hide();
            }
        }
    }

    QVector<QWidget*> children_;
    int gap_;
    bool centred_;
    int maxLines_ = 0;
    QWidget* more_ = nullptr;
    std::function<void(QWidget*, int)> moreLabel_;
};

}  // namespace vault::ui
