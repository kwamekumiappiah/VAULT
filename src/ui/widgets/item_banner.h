#pragma once

#include <QPixmap>
#include <QString>
#include <QWidget>

class QVariantAnimation;

namespace vault::ui {

// The detail card's banner (W3): it stretches across the whole top of the card, behind the
// item's logo, title and buttons (which sit on it directly, with no card of their own), and
// fades out towards the tabs, as in vault-main.png. Made from what VAULT already keeps for the
// site (its logo and preview picture, downloaded with the icon in W2's way):
//   - a soft gradient in the site logo's main colours (core::banner::main_colours), faint on
//     the left where the title is, stronger on the right;
//   - the site's own preview picture (og:image, downloaded with its logo, W3) when it has one,
//     darkened on the left so the title stays readable; otherwise the logo as a pattern of small,
//     sharp copies fading out towards the left;
//   - a light glass sheen.
// Without a logo, or with a colourless one, the gradient uses the letter tile's colour. A logo
// that arrives later fades in with its banner (kNormal, W2); another item's banner cross-fades
// in like the rest of the card (kNormal). Each banner is drawn once per item and size.
//
// EntryDetail places it at its top and keeps it under everything else; it ignores the mouse.
class ItemBanner : public QWidget {
public:
    explicit ItemBanner(QWidget* parent);

    void setEntry(const QString& title, const QString& website);
    void clearEntry();  // locking or no item: no banner, nothing about the item kept

    // How far the banner reaches below the header (px): its fade-out.
    static constexpr int kFadeBelow = 56;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Cached {
        QString key;
        QPixmap pixmap;
    };
    // The whole banner as it looks now (letter one, logo one fading in).
    QPixmap current() const;
    // The banner for this size: the site's own `picture` if given, else the colour banner from the
    // logo (`icon`) or, with neither, from the letter colour.
    QPixmap banner(const QPixmap& icon, const QPixmap& picture, Cached& cache) const;

    QString title_;
    QString website_;
    bool hasEntry_ = false;
    QPixmap previous_;  // the last item's banner, fading out
    qreal switchProgress_ = 1.0;
    QVariantAnimation* switch_ = nullptr;
    mutable Cached letter_;
    mutable Cached logo_;
    mutable Cached picture_;
};

}  // namespace vault::ui
