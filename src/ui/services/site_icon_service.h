#pragma once

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QString>

#include "core/site_icon.h"

class QNetworkAccessManager;
class QNetworkReply;

namespace vault::ui {

// Website icons (W2): downloads each site's own icon and keeps it, ready to draw, while the
// vault is unlocked. The rules (which sites, which addresses, which files) are core::site_icon's;
// this class only does the downloading (Qt Network) and turns each file into a clean 64x64 PNG.
//
// For each site, one at a time per site and at most kParallel sites at once:
//   1. https://<host>/favicon.ico;
//   2. if that isn't a usable image: the home page (at most core::site_icon::kMaxPageBytes) and
//      the <link rel="icon"> addresses it names, best first.
// Redirects are followed by hand, only to the same site (core::site_icon::url_allowed), at most
// kMaxRedirects times. No cookies are sent or kept, no log-ins are answered, and every file is
// cut off past its size limit. A site that answers but has no usable icon is reported as "none"
// (stored, asked again after 30 days); a site that can't be reached at all isn't stored and is
// asked again when Windows reports a connection.
//
// While off (the "Show website icons" setting), nothing is downloaded and nothing is drawn.
// clear() (locking) stops every download and forgets every icon.
//
// One instance, made by AppWindow; drawing code finds it through instance().
class SiteIconService : public QObject {
    Q_OBJECT

public:
    explicit SiteIconService(QObject* parent);
    ~SiteIconService() override;

    // The app's service, or nullptr before AppWindow made it.
    static SiteIconService* instance();

    // On/off (the setting). Off stops every download and forgets the icons in memory.
    void setEnabled(bool enabled);
    [[nodiscard]] bool enabled() const { return enabled_; }

    // The icons and banners kept in the vault, after unlocking. Shown at once (no fade).
    void load(const std::map<std::string, core::site_icon::SiteIcon>& icons,
              const std::map<std::string, core::site_icon::SiteBanner>& banners);
    // Asks for the icons and banners of these websites (a credential's Website field each) that
    // aren't kept yet or are due again (core::site_icon::needs_fetch, banner_needs_fetch). Sites
    // already asked for since unlocking are skipped, so calling this after every change is cheap.
    void request(const std::vector<std::string>& websites,
                 const std::map<std::string, core::site_icon::SiteIcon>& icons,
                 const std::map<std::string, core::site_icon::SiteBanner>& banners);
    // Locking: stops every download and forgets everything (icons, banners, queue, site names).
    void clear();

    // The icon for a credential's website, `side` device pixels square (scaled smoothly once and
    // remembered; 0 = as kept), or a null pixmap. `opacity` (if given) is how far a newly
    // downloaded icon has faded in, 0..1.
    [[nodiscard]] QPixmap iconFor(const QString& website, int side, qreal* opacity = nullptr) const;
    // W3: the banner picture for a credential's website (kBannerWidth x kBannerHeight), or a null
    // pixmap; `opacity` as for iconFor.
    [[nodiscard]] QPixmap bannerFor(const QString& website, qreal* opacity = nullptr) const;

signals:
    // A site was asked: its icon (or "none", png empty) is to be saved in the vault.
    void iconFetched(const vault::core::site_icon::SiteIcon& icon);
    // W3: the same for its banner picture (jpeg empty = none).
    void bannerFetched(const vault::core::site_icon::SiteBanner& banner);
    // Something to draw changed (an icon or banner arrived or faded a step, or they were cleared).
    void iconsChanged();

private:
    static constexpr int kParallel = 3;        // sites downloaded at the same time
    static constexpr int kTimeoutMs = 8000;    // per request

    struct Wants {
        bool icon = false;
        bool banner = false;
    };
    // One site's downloads: Favicon -> Home -> Link... for the icon, then Preview for the banner
    // (the home page is read once for both).
    enum class Step { Favicon, Home, Link, Preview };
    struct Job {
        std::string host;
        Wants wants;
        Step step = Step::Favicon;
        bool iconDone = false;
        bool bannerDone = false;
        bool homeRead = false;           // the home page was asked for (read or failed)
        std::vector<std::string> links;  // icon links from the home page, best first
        std::size_t nextLink = 0;
        std::optional<std::string> preview;  // the preview picture the home page names
        bool previewTried = false;
        int redirects = 0;               // in the current step
        bool redirecting = false;        // the next fetch follows a redirect (keeps the count)
        bool answered = false;           // the site answered at least once (it is reachable)
        bool tooBig = false;             // the current file passed its size limit
        QByteArray page;                 // the home page read so far
        bool pageFull = false;           // ... and it reached kMaxPageBytes
        int bestSide = 0;                // the largest usable icon found so far (its source size)
        QByteArray bestPng;
        QImage bestImage;
        QNetworkReply* reply = nullptr;
    };

    void startNext();
    void fetch(Job& job, const QString& url);
    void finished(const std::string& host);
    void stepFailed(Job& job);
    void advance(Job& job);  // the next download for this site, or the end
    void finishIcon(Job& job);
    void finishBanner(Job& job, const QByteArray& jpeg, const QPixmap& pixmap);
    void endJob(Job& job, bool unreachable);  // deletes the job
    void showNew(QHash<QString, qreal>& fading, QHash<QString, QPixmap>& shown, const QString& host,
                 const QPixmap& pixmap);  // with the fade-in
    [[nodiscard]] QString hostOf(const QString& website) const;
    [[nodiscard]] bool offline() const;
    void onlineAgain();

    QNetworkAccessManager* network_ = nullptr;
    bool enabled_ = false;
    std::map<std::string, std::unique_ptr<Job>> jobs_;  // being downloaded, by host
    std::deque<std::string> queue_;                     // waiting
    std::set<std::string> asked_;                       // queued, downloading or done since unlocking
    std::map<std::string, Wants> wants_;                // what each queued site is asked for
    std::set<std::string> unreachable_;                 // to try again when back online
    QHash<QString, QPixmap> icons_;                     // by host
    QHash<QString, QPixmap> banners_;                   // by host (W3)
    QHash<QString, qreal> fading_;                      // by host: newly arrived icons, fading in
    QHash<QString, qreal> bannerFading_;                // by host: newly arrived banners, fading in
    mutable QHash<QString, QString> hosts_;             // website -> host ("" = none), a cache
    mutable QHash<QString, QPixmap> scaled_;            // "host|side" -> the icon at that size, a cache
};

}  // namespace vault::ui