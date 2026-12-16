#pragma once

#include <QImage>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

namespace vault::ui {

// The window's background: deep navy with soft pools of blue light, the banner image (with
// edges that fade into the window) and a soft blue glow around the main glass panels. The
// panels are see-through, so this light shows through them. It is drawn once per size and
// kept, so it costs nothing while the window is in use.
class AmbientBackground : public QWidget {
    Q_OBJECT

public:
    explicit AmbientBackground(QWidget* parent = nullptr);

    // Where the banner goes, in this widget's coordinates; an empty rect hides it.
    void setBannerRect(const QRect& rect);

    // A panel to glow around (only while it is visible). Its moves and resizes are followed.
    void addGlowPanel(QWidget* panel);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void invalidate();          // redraw the kept picture on the next paint
    QPixmap render() const;      // light, banner and glows at the current size
    QPixmap bannerPicture(const QSize& size) const;  // the banner cropped to fill `size`, edges faded

    QImage banner_;
    QRect bannerRect_;
    QList<QPointer<QWidget>> glowPanels_;
    QPixmap cache_;
    mutable QPixmap bannerCache_;
};

}  // namespace vault::ui
