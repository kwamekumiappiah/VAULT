#include "ui/widgets/halo_label.h"

#include <QPainter>
#include <QStyle>

#include "ui/palette.h"

namespace vault::ui {

void HaloLabel::paintEvent(QPaintEvent* event) {
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::TextAntialiasing);
        painter.setFont(font());
        const QRect area = contentsRect().adjusted(margin(), margin(), -margin(), -margin());
        const int flags = static_cast<int>(alignment()) | (wordWrap() ? Qt::TextWordWrap : 0);
        // Two rings: a firm one close to the letters, a fainter one further out.
        for (const auto& [radius, alpha] : {std::pair{2.0, 0.28}, std::pair{1.0, 0.55}}) {
            QColor halo(palette::kBgMain);
            halo.setAlphaF(alpha);
            painter.setPen(halo);
            for (int step = 0; step < 8; ++step) {
                static const int kDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
                static const int kDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
                painter.drawText(area.translated(qRound(kDx[step] * radius), qRound(kDy[step] * radius)), flags, text());
            }
        }
    }
    QLabel::paintEvent(event);  // the text itself, in its own colour, on top
}

}  // namespace vault::ui
