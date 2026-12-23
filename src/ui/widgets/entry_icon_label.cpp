#include "ui/widgets/entry_icon_label.h"

#include <QPixmap>

#include "ui/painting.h"
#include "ui/services/site_icon_service.h"

namespace vault::ui {

EntryIconLabel::EntryIconLabel(int side, QWidget* parent) : QLabel(parent), side_(side) {
    setFixedSize(side, side);
    setAlignment(Qt::AlignCenter);
    if (SiteIconService* icons = SiteIconService::instance()) {
        connect(icons, &SiteIconService::iconsChanged, this, [this] {
            if (hasEntry_ && !website_.isEmpty()) {
                render();
            }
        });
    }
}

void EntryIconLabel::setEntry(const QString& title, const QString& website) {
    title_ = title;
    website_ = website;
    hasEntry_ = true;
    render();
}

void EntryIconLabel::clearEntry() {
    title_.clear();
    website_.clear();
    hasEntry_ = false;
    clear();
}

void EntryIconLabel::render() {
    setPixmap(entryIconPixmap(title_, website_, side_, devicePixelRatioF()));
}

}  // namespace vault::ui
