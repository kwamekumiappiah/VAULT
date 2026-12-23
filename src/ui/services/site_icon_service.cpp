#include "ui/services/site_icon_service.h"

#include <algorithm>
#include <chrono>

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QUrl>
#include <QVariantAnimation>

#include "ui/motion.h"
#include "ui/palette.h"

namespace vault::ui {

namespace site = core::site_icon;

namespace {

SiteIconService* g_instance = nullptr;

std::int64_t nowSeconds() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

const char* formatOf(site::ImageType type) {
    switch (type) {
    case site::ImageType::Png:
        return "PNG";
    case site::ImageType::Ico:
        return "ICO";
    case site::ImageType::Jpeg:
        return "JPEG";
    case site::ImageType::Gif:
        return "GIF";
    case site::ImageType::None:
        break;
    }
    return nullptr;
}

// A downloaded file as VAULT's own 64x64 PNG (the file itself is never kept), or nothing if it
// isn't one of the accepted image types, is too large, doesn't decode or is fully transparent.
// From an .ico with several sizes, the largest (up to 512 px) is used.
bool cleanIcon(const QByteArray& bytes, QByteArray& png, QImage& cleaned, int& sourceSide) {
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.constData());
    const char* format = formatOf(site::sniff_image(data, static_cast<std::size_t>(bytes.size())));
    if (format == nullptr || static_cast<std::size_t>(bytes.size()) > site::kMaxIconBytes) {
        return false;
    }
    QByteArray copy = bytes;
    QBuffer buffer(&copy);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setDecideFormatFromContent(false);  // only the type its first bytes showed
    constexpr int kLargest = 512;
    int best = -1;
    int bestSide = 0;
    const int count = std::max(1, std::min(reader.imageCount(), 32));
    for (int i = 0; i < count; ++i) {
        if (i > 0 && !reader.jumpToImage(i)) {
            break;
        }
        const QSize size = reader.size();
        const int side = std::max(size.width(), size.height());
        if (size.isValid() && side <= kLargest && side > bestSide) {
            best = i;
            bestSide = side;
        }
    }
    if (best < 0 || !reader.jumpToImage(best)) {
        // Some readers can't jump (a single image): start again at the first one.
        buffer.seek(0);
        reader.setDevice(&buffer);
        reader.setFormat(format);
        const QSize size = reader.size();
        if (!size.isValid() || std::max(size.width(), size.height()) > 4 * kLargest) {
            return false;
        }
    }
    const QImage image = reader.read();
    if (image.isNull() || image.width() < 1 || image.height() < 1) {
        return false;
    }

    QImage canvas(site::kIconSide, site::kIconSide, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    {
        const QImage scaled = image.scaled(site::kIconSide, site::kIconSide, Qt::KeepAspectRatio,
                                           Qt::SmoothTransformation);
        QPainter painter(&canvas);
        painter.drawImage((site::kIconSide - scaled.width()) / 2, (site::kIconSide - scaled.height()) / 2, scaled);
    }
    bool visible = false;
    for (int y = 0; y < canvas.height() && !visible; ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(canvas.constScanLine(y));
        for (int x = 0; x < canvas.width(); ++x) {
            if (qAlpha(line[x]) > 16) {
                visible = true;
                break;
            }
        }
    }
    if (!visible) {
        return false;
    }
    png.clear();
    QBuffer out(&png);
    out.open(QIODevice::WriteOnly);
    if (!canvas.save(&out, "PNG") || png.isEmpty() || static_cast<std::size_t>(png.size()) > site::kMaxStoredBytes) {
        return false;
    }
    cleaned = canvas;
    sourceSide = std::max(image.width(), image.height());
    return true;
}

// How an icon is shown on VAULT's dark panels. A logo drawn in black or dark grey only (GitHub's
// cat, for one) would vanish against navy, so it is shown in the light text colour instead, as
// sites do in their own dark mode. Colourful icons are shown as they are. (The stored PNG is
// never changed.)
QPixmap forDarkPanels(QImage image) {
    image = image.convertToFormat(QImage::Format_ARGB32);
    int opaque = 0;
    int darkGrey = 0;
    for (int y = 0; y < image.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 128) {
                continue;
            }
            ++opaque;
            const int high = std::max({qRed(pixel), qGreen(pixel), qBlue(pixel)});
            const int low = std::min({qRed(pixel), qGreen(pixel), qBlue(pixel)});
            if (high < 90 && high - low < 40) {
                ++darkGrey;
            }
        }
    }
    if (opaque > 0 && darkGrey * 10 >= opaque * 9) {
        const QColor light(palette::kTextPrimary);
        for (int y = 0; y < image.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                line[x] = qRgba(light.red(), light.green(), light.blue(), qAlpha(line[x]));
            }
        }
    }
    return QPixmap::fromImage(image);
}

// A downloaded preview picture as VAULT's own banner: cut to kBannerWidth x kBannerHeight from
// its middle (it keeps its proportions) and saved again as a JPEG, smaller each try until it fits
// kMaxStoredBannerBytes. Nothing if it isn't a PNG/JPEG/GIF, is narrower than kMinPreviewWidth,
// absurdly large, or doesn't decode.
bool cleanBanner(const QByteArray& bytes, QByteArray& jpeg, QImage& cleaned) {
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.constData());
    const site::ImageType type = site::sniff_image(data, static_cast<std::size_t>(bytes.size()));
    if (type != site::ImageType::Png && type != site::ImageType::Jpeg && type != site::ImageType::Gif) {
        return false;
    }
    QByteArray copy = bytes;
    QBuffer buffer(&copy);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, formatOf(type));
    reader.setDecideFormatFromContent(false);
    const QSize size = reader.size();
    if (!size.isValid() || size.width() < site::kMinPreviewWidth || size.width() > 8192 || size.height() > 8192 ||
        size.height() < 1) {
        return false;
    }
    const QImage image = reader.read();
    if (image.isNull()) {
        return false;
    }
    const QSize target(site::kBannerWidth, site::kBannerHeight);
    const QImage filled = image.scaled(target, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QImage canvas(target, QImage::Format_RGB32);
    canvas.fill(QColor(palette::kBgPanel));  // under a see-through picture: the panel's own colour
    {
        QPainter painter(&canvas);
        painter.drawImage((target.width() - filled.width()) / 2, (target.height() - filled.height()) / 2, filled);
    }
    for (const int quality : {82, 70, 58, 46}) {
        jpeg.clear();
        QBuffer out(&jpeg);
        out.open(QIODevice::WriteOnly);
        if (canvas.save(&out, "JPEG", quality) && !jpeg.isEmpty() &&
            static_cast<std::size_t>(jpeg.size()) <= site::kMaxStoredBannerBytes) {
            cleaned = canvas;
            return true;
        }
    }
    return false;
}
// True if the reply never reached the site (no answer at all): the site may be fine, so it is
// asked again later instead of being stored as "no icon".
bool unreachable(const QNetworkReply* reply) {
    return !reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid();
}

}  // namespace

SiteIconService::SiteIconService(QObject* parent) : QObject(parent), network_(new QNetworkAccessManager(this)) {
    g_instance = this;
    network_->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    network_->setAutoDeleteReplies(false);

    // "Back online": Windows' own network list (the networklistmanager plugin), if it loads.
    if (QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability)) {
        if (QNetworkInformation* info = QNetworkInformation::instance()) {
            connect(info, &QNetworkInformation::reachabilityChanged, this,
                    [this](QNetworkInformation::Reachability reachability) {
                        if (reachability == QNetworkInformation::Reachability::Online) {
                            onlineAgain();
                        }
                    });
        }
    }
}

SiteIconService::~SiteIconService() {
    clear();
    if (g_instance == this) {
        g_instance = nullptr;
    }
}

SiteIconService* SiteIconService::instance() { return g_instance; }

void SiteIconService::setEnabled(bool enabled) {
    if (enabled == enabled_) {
        return;
    }
    if (!enabled) {
        clear();
    }
    enabled_ = enabled;
    emit iconsChanged();
}

void SiteIconService::load(const std::map<std::string, site::SiteIcon>& icons,
                           const std::map<std::string, site::SiteBanner>& banners) {
    if (!enabled_) {
        return;
    }
    for (const auto& [host, icon] : icons) {
        QImage image;
        if (!icon.png.empty() &&
            image.loadFromData(icon.png.data(), static_cast<qsizetype>(icon.png.size()), "PNG")) {
            icons_.insert(QString::fromStdString(host), forDarkPanels(image));
        }
    }
    for (const auto& [host, banner] : banners) {
        QPixmap pixmap;
        if (!banner.jpeg.empty() &&
            pixmap.loadFromData(banner.jpeg.data(), static_cast<uint>(banner.jpeg.size()), "JPEG")) {
            banners_.insert(QString::fromStdString(host), pixmap);
        }
    }
    scaled_.clear();
    emit iconsChanged();
}

void SiteIconService::request(const std::vector<std::string>& websites,
                              const std::map<std::string, site::SiteIcon>& icons,
                              const std::map<std::string, site::SiteBanner>& banners) {
    if (!enabled_) {
        return;
    }
    const std::int64_t now = nowSeconds();
    for (const std::string& website : websites) {
        const std::optional<std::string> host = site::icon_host(website);
        if (!host || asked_.count(*host) != 0) {
            continue;
        }
        const auto icon = icons.find(*host);
        const auto banner = banners.find(*host);
        Wants wants;
        wants.icon = site::needs_fetch(icon == icons.end() ? nullptr : &icon->second, now);
        wants.banner = site::banner_needs_fetch(banner == banners.end() ? nullptr : &banner->second, now);
        if (!wants.icon && !wants.banner) {
            continue;
        }
        asked_.insert(*host);
        wants_[*host] = wants;
        queue_.push_back(*host);
    }
    startNext();
}

void SiteIconService::clear() {
    // Take the jobs out first: aborting a reply calls finished() at once.
    std::map<std::string, std::unique_ptr<Job>> jobs = std::move(jobs_);
    jobs_.clear();
    for (auto& [host, job] : jobs) {
        if (job->reply != nullptr) {
            job->reply->disconnect(this);
            job->reply->abort();
            job->reply->deleteLater();
        }
    }
    queue_.clear();
    asked_.clear();
    wants_.clear();
    unreachable_.clear();
    icons_.clear();
    banners_.clear();
    fading_.clear();
    bannerFading_.clear();
    hosts_.clear();
    scaled_.clear();
    emit iconsChanged();
}

QPixmap SiteIconService::iconFor(const QString& website, int side, qreal* opacity) const {
    if (opacity != nullptr) {
        *opacity = 1.0;
    }
    if (!enabled_ || website.isEmpty()) {
        return {};
    }
    const QString host = hostOf(website);
    if (host.isEmpty()) {
        return {};
    }
    const auto found = icons_.constFind(host);
    if (found == icons_.constEnd()) {
        return {};
    }
    if (opacity != nullptr) {
        *opacity = fading_.value(host, 1.0);
    }
    if (side <= 0) {
        return *found;
    }
    const QString key = host + '|' + QString::number(side);
    const auto ready = scaled_.constFind(key);
    if (ready != scaled_.constEnd()) {
        return *ready;
    }
    const QPixmap sized = found->scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (scaled_.size() > 2048) {
        scaled_.clear();  // a cache, never a growing list
    }
    scaled_.insert(key, sized);
    return sized;
}

QPixmap SiteIconService::bannerFor(const QString& website, qreal* opacity) const {
    if (opacity != nullptr) {
        *opacity = 1.0;
    }
    if (!enabled_ || website.isEmpty()) {
        return {};
    }
    const QString host = hostOf(website);
    const auto found = host.isEmpty() ? banners_.constEnd() : banners_.constFind(host);
    if (found == banners_.constEnd()) {
        return {};
    }
    if (opacity != nullptr) {
        *opacity = bannerFading_.value(host, 1.0);
    }
    return *found;
}

QString SiteIconService::hostOf(const QString& website) const {
    const auto cached = hosts_.constFind(website);
    if (cached != hosts_.constEnd()) {
        return *cached;
    }
    const std::optional<std::string> host = site::icon_host(website.toStdString());
    const QString result = host ? QString::fromStdString(*host) : QString();
    if (hosts_.size() > 4096) {
        hosts_.clear();  // a cache, never a growing list
    }
    hosts_.insert(website, result);
    return result;
}

bool SiteIconService::offline() const {
    const QNetworkInformation* info = QNetworkInformation::instance();
    return info != nullptr && info->reachability() == QNetworkInformation::Reachability::Disconnected;
}

void SiteIconService::onlineAgain() {
    if (!enabled_) {
        return;
    }
    for (const std::string& host : unreachable_) {
        queue_.push_back(host);  // still in asked_ and wants_, so request() won't add it twice
    }
    unreachable_.clear();
    startNext();
}

void SiteIconService::startNext() {
    while (enabled_ && !queue_.empty() && static_cast<int>(jobs_.size()) < kParallel && !offline()) {
        const std::string host = queue_.front();
        queue_.pop_front();
        const auto wanted = wants_.find(host);
        if (wanted == wants_.end()) {
            continue;
        }
        auto job = std::make_unique<Job>();
        job->host = host;
        job->wants = wanted->second;
        job->iconDone = !job->wants.icon;
        job->bannerDone = !job->wants.banner;
        Job& started = *job;
        jobs_[host] = std::move(job);
        if (started.wants.icon) {
            started.step = Step::Favicon;
            fetch(started, QString::fromStdString(site::favicon_url(host)));
        } else {
            started.step = Step::Home;  // only the banner: its picture is named in the home page
            fetch(started, QString::fromStdString(site::home_url(host)));
        }
    }
}

void SiteIconService::fetch(Job& job, const QString& url) {
    job.redirects = job.redirecting ? job.redirects : 0;
    job.redirecting = false;
    QNetworkRequest request{QUrl(url, QUrl::StrictMode)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    // Nothing about the person goes with the request: no cookies in or out, no saved log-ins.
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setTransferTimeout(kTimeoutMs);
    // A plain browser name, so no site learns this came from a password manager.
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64)"));
    request.setRawHeader("Accept", job.step == Step::Home      ? "text/html"
                                   : job.step == Step::Preview ? "image/jpeg,image/png,image/*;q=0.8"
                                                               : "image/png,image/x-icon,image/*;q=0.8");

    const std::size_t limit = job.step == Step::Home      ? site::kMaxPageBytes
                              : job.step == Step::Preview ? site::kMaxPreviewBytes
                                                          : site::kMaxIconBytes;
    job.tooBig = false;
    QNetworkReply* reply = network_->get(request);
    job.reply = reply;
    const std::string host = job.host;
    connect(reply, &QNetworkReply::downloadProgress, this, [this, host, reply, limit](qint64 received, qint64 total) {
        const auto found = jobs_.find(host);
        if (found == jobs_.end() || found->second->reply != reply) {
            return;
        }
        if (static_cast<std::size_t>(std::max(received, total)) > limit) {
            if (found->second->step == Step::Home) {
                return;  // a long page: only its start is read (see finished)
            }
            found->second->tooBig = true;
            reply->abort();
        }
    });
    if (job.step == Step::Home) {
        job.page.clear();
        connect(reply, &QNetworkReply::readyRead, this, [this, host, reply, limit] {
            const auto found = jobs_.find(host);
            if (found == jobs_.end() || found->second->reply != reply) {
                return;
            }
            Job& page = *found->second;
            page.page += reply->readAll();
            if (static_cast<std::size_t>(page.page.size()) >= limit) {
                page.pageFull = true;
                reply->abort();  // enough of the page: what VAULT needs is near the top
            }
        });
    }
    connect(reply, &QNetworkReply::finished, this, [this, host] { finished(host); });
}

void SiteIconService::finished(const std::string& host) {
    const auto found = jobs_.find(host);
    if (found == jobs_.end()) {
        return;
    }
    Job& job = *found->second;
    QNetworkReply* reply = job.reply;
    job.reply = nullptr;
    if (reply == nullptr) {
        return;
    }
    reply->deleteLater();
    const bool pageFull = job.step == Step::Home && job.pageFull;
    QByteArray body = reply->readAll();
    if (job.step == Step::Home) {
        body = job.page + body;
        job.page.clear();
        job.pageFull = false;
    }

    if (!pageFull && unreachable(reply)) {
        if (!job.answered) {
            endJob(job, true);  // never reached the site: asked again when back online
            return;
        }
        stepFailed(job);  // the site answered before: only this file failed
        return;
    }
    job.answered = true;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    // A redirect: followed only to the same site, over https, a few times.
    if (status >= 300 && status < 400 && status != 304) {
        const QUrl target = reply->url().resolved(reply->header(QNetworkRequest::LocationHeader).toUrl());
        const std::string next = target.toString(QUrl::FullyEncoded).toStdString();
        if (target.isValid() && ++job.redirects <= site::kMaxRedirects && site::url_allowed(host, next)) {
            job.redirecting = true;
            fetch(job, target.toString(QUrl::FullyEncoded));
            return;
        }
        stepFailed(job);
        return;
    }
    if ((status != 200 && !pageFull) || job.tooBig) {
        stepFailed(job);
        return;
    }

    switch (job.step) {
    case Step::Home: {
        job.homeRead = true;
        const QByteArray page = body.left(static_cast<qsizetype>(site::kMaxPageBytes));
        const std::string_view html(page.constData(), static_cast<std::size_t>(page.size()));
        const std::string pageHost = reply->url().host().toLower().toStdString();
        if (!job.iconDone) {
            job.links = site::icon_links(host, html, pageHost);
            job.nextLink = 0;
        }
        if (!job.bannerDone) {
            job.preview = site::preview_image(host, html, pageHost);
        }
        advance(job);
        return;
    }
    case Step::Preview: {
        job.previewTried = true;
        QByteArray jpeg;
        QImage cleaned;
        if (cleanBanner(body, jpeg, cleaned)) {
            finishBanner(job, jpeg, QPixmap::fromImage(cleaned));
        }
        advance(job);
        return;
    }
    case Step::Favicon:
    case Step::Link: {
        QByteArray png;
        QImage cleaned;
        int side = 0;
        if (cleanIcon(body, png, cleaned, side) && side > job.bestSide) {
            job.bestSide = side;
            job.bestPng = png;
            job.bestImage = cleaned;
            if (side >= site::kGoodSide) {
                finishIcon(job);  // sharp enough: stop looking
            }
        }
        advance(job);  // keep looking for a larger one; the best so far is kept
        return;
    }
    }
}

void SiteIconService::stepFailed(Job& job) {
    if (job.step == Step::Home) {
        job.homeRead = true;  // tried: no links, no preview picture
    } else if (job.step == Step::Preview) {
        job.previewTried = true;
    }
    advance(job);
}

void SiteIconService::advance(Job& job) {
    // The icon first: the favicon, then the home page, then its icon links.
    if (!job.iconDone) {
        if (!job.homeRead) {
            job.step = Step::Home;
            fetch(job, QString::fromStdString(site::home_url(job.host)));
            return;
        }
        if (job.nextLink < job.links.size()) {
            job.step = Step::Link;
            const std::string link = job.links[job.nextLink++];
            fetch(job, QString::fromStdString(link));
            return;
        }
        finishIcon(job);  // the largest one found, or none
    }
    // Then the banner: the preview picture the home page named.
    if (!job.bannerDone) {
        if (!job.homeRead) {
            job.step = Step::Home;
            fetch(job, QString::fromStdString(site::home_url(job.host)));
            return;
        }
        if (job.preview && !job.previewTried) {
            job.step = Step::Preview;
            fetch(job, QString::fromStdString(*job.preview));
            return;
        }
        finishBanner(job, {}, {});  // none
    }
    endJob(job, false);
}

void SiteIconService::finishIcon(Job& job) {
    if (job.iconDone) {
        return;
    }
    job.iconDone = true;
    site::SiteIcon icon;
    icon.host = job.host;
    icon.checked_at = nowSeconds();
    if (job.bestSide > 0) {
        icon.png.assign(job.bestPng.begin(), job.bestPng.end());
        showNew(fading_, icons_, QString::fromStdString(job.host), forDarkPanels(job.bestImage));
    }
    emit iconFetched(icon);  // png empty: the site had no usable icon
}

void SiteIconService::finishBanner(Job& job, const QByteArray& jpeg, const QPixmap& pixmap) {
    if (job.bannerDone) {
        return;
    }
    job.bannerDone = true;
    site::SiteBanner banner;
    banner.host = job.host;
    banner.checked_at = nowSeconds();
    if (!jpeg.isEmpty()) {
        banner.jpeg.assign(jpeg.begin(), jpeg.end());
        showNew(bannerFading_, banners_, QString::fromStdString(job.host), pixmap);
    }
    emit bannerFetched(banner);  // jpeg empty: the site had no usable preview picture
}

void SiteIconService::endJob(Job& job, bool unreachable) {
    const std::string host = job.host;  // a copy: the job is deleted next
    if (unreachable) {
        unreachable_.insert(host);
    } else {
        wants_.erase(host);
    }
    jobs_.erase(host);
    startNext();
}

void SiteIconService::showNew(QHash<QString, qreal>& fading, QHash<QString, QPixmap>& shown, const QString& host,
                              const QPixmap& pixmap) {
    const bool replacing = shown.contains(host);  // the daily check: a changed picture just swaps in
    shown.insert(host, pixmap);
    scaled_.clear();  // sizes made from the old one
    if (replacing || !motion::enabled()) {
        emit iconsChanged();
        return;
    }
    // The new picture fades in (over the letter tile, or over the plain banner).
    fading.insert(host, 0.0);
    auto* fade = new QVariantAnimation(this);
    fade->setDuration(motion::kNormal);
    fade->setEasingCurve(motion::easing());
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    QHash<QString, qreal>* map = &fading;
    connect(fade, &QVariantAnimation::valueChanged, this, [this, map, host](const QVariant& value) {
        if (map->contains(host)) {
            map->insert(host, value.toReal());
            emit iconsChanged();
        }
    });
    connect(fade, &QVariantAnimation::finished, this, [this, map, host] {
        map->remove(host);
        emit iconsChanged();
    });
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

}  // namespace vault::ui