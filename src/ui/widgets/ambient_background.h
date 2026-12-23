#pragma once

#include <QImage>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

class QPainterPath;

namespace vault::ui {

// The window's background: deep navy with soft pools of blue light, the banner image (with
// edges that fade into the window) and a soft blue glow around the main glass panels. The
// panels are see-through, so this light shows through them. It is drawn once per size and
// kept, so it costs nothing while the window is in use.
class AmbientBackground : public QWidget {
    Q_OBJECT

public:
    explicit AmbientBackground(QWidget* parent = nullptr);
    ~AmbientBackground() override;

    // Where the banner goes, in this widget's coordinates; an empty rect hides it.
    void setBannerRect(const QRect& rect);

    // A panel to glow around (only its visible part, while it is visible). Its moves and resizes
    // are followed, and so is scrolling: the widgets it sits in moving.
    void addGlowPanel(QWidget* panel);

    // Liquid glass: paints the frosted (blurred, slightly brightened) background that lies
    // behind `panel`, inside `shape` (in the panel's coordinates). Returns false if there is
    // no background to show (then the glass falls back to a plain tint).
    static bool paintBackdrop(QPainter& painter, const QWidget* panel, const QPainterPath& shape);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void invalidate();          // redraw everything on the next paint (size or banner changed)
    void invalidateGlows();     // redraw only the glows (a panel moved or scrolled)
    QPixmap render();
    QPixmap renderBase();        // light and banner at the current size            // the glows on top of base_ (redrawn first if needed, with frosted_)
    QPixmap bannerPicture(const QSize& size) const;  // the banner cropped to fill `size`, edges faded

    QImage banner_;
    QRect bannerRect_;
    QList<QPointer<QWidget>> glowPanels_;
    QPixmap cache_;
    int drawnAt_ = 0;  // palette::generation() the pictures were drawn at (M17)
    QPixmap base_;               // light and banner, without the glows
    QPixmap frosted_;            // the background blurred, for the glass to show
    mutable QPixmap bannerCache_;
    static AmbientBackground* instance_;
};

}  // namespace vault::ui
