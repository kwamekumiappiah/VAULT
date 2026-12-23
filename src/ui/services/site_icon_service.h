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

    // The icons kept in the vault, after unlocking. Shown at once (no fade).
    void load(const std::map<std::string, core::site_icon::SiteIcon>& stored);
    // Asks for the icons of these websites (a credential's Website field each) that aren't kept
    // yet or are due again (core::site_icon::needs_fetch). Sites already asked for since
    // unlocking are skipped, so calling this after every change is cheap.
    void request(const std::vector<std::string>& websites,
                 const std::map<std::string, core::site_icon::SiteIcon>& stored);
    // Locking: stops every download and forgets everything (icons, queue, site names).
    void clear();

    // The icon for a credential's website, `side` device pixels square (scaled smoothly once and
    // remembered), or a null pixmap. `opacity` (if given) is how far a newly downloaded icon has
    // faded in, 0..1.
    [[nodiscard]] QPixmap iconFor(const QString& website, int side, qreal* opacity = nullptr) const;

signals:
    // A site was asked: its icon (or "none", png empty) is to be saved in the vault.
    void iconFetched(const vault::core::site_icon::SiteIcon& icon);
    // Something to draw changed (an icon arrived or faded a step, or they were cleared).
    void iconsChanged();

private:
    static constexpr int kParallel = 3;        // sites downloaded at the same time
    static constexpr int kTimeoutMs = 8000;    // per request

    enum class Step { Favicon, Home, Link };
    struct Job {
        std::string host;
        Step step = Step::Favicon;
        std::vector<std::string> links;  // from the home page, best first
        std::size_t nextLink = 0;
        int redirects = 0;               // in the current step
        bool answered = false;           // the site answered at least once (it is reachable)
        bool tooBig = false;             // the current file passed its size limit
        QByteArray page;                 // the home page read so far
        bool pageFull = false;           // ... and it reached kMaxPageBytes
        int bestSide = 0;                // the largest usable icon found so far (its source size)
        QByteArray bestPng;
        QImage bestImage;
        QNetworkReply* reply = nullptr;
    };
    enum class Outcome { Icon, NoIcon, Unreachable };

    void startNext();
    void fetch(Job& job, const QString& url);
    void finished(const std::string& host);
    void nextStep(Job& job);
    // host by value: the job (which may own the string passed in) is deleted here.
    void done(std::string host, Outcome outcome, const QByteArray& png = {}, const QPixmap& pixmap = {});
    void showNew(const QString& host, const QPixmap& pixmap);  // with the fade-in
    [[nodiscard]] QString hostOf(const QString& website) const;
    [[nodiscard]] bool offline() const;
    void onlineAgain();

    QNetworkAccessManager* network_ = nullptr;
    bool enabled_ = false;
    std::map<std::string, std::unique_ptr<Job>> jobs_;  // being downloaded, by host
    std::deque<std::string> queue_;                     // waiting
    std::set<std::string> asked_;                       // queued, downloading or done since unlocking
    std::set<std::string> unreachable_;                 // to try again when back online
    QHash<QString, QPixmap> icons_;                     // by host
    QHash<QString, qreal> fading_;                      // by host: newly arrived, fading in
    mutable QHash<QString, QString> hosts_;             // website -> host ("" = none), a cache
    mutable QHash<QString, QPixmap> scaled_;            // "host|side" -> the icon at that size, a cache
};

}  // namespace vault::ui
