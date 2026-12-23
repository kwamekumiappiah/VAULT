#include "ui/widgets/security_tab.h"
#include "ui/text.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>

#include "core/vault_stats.h"  // time_ago
#include "ui/generator_support.h"  // strengthName, strengthColor
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/widgets/elided_label.h"
#include "ui/widgets/field_card.h"

namespace vault::ui {

void setTone(QLabel* label, const char* tone) {
    if (label->property("tone").toString() == tone) {
        return;
    }
    label->setProperty("tone", tone);
    label->style()->unpolish(label);
    label->style()->polish(label);
}

namespace {

QLabel* wrapped(QWidget* parent, const char* objectName = "fieldValue") {
    auto* label = new QLabel(parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

// How full the bar is for each level (six steps, like the generator's bar).
qreal fractionOf(core::Strength strength) {
    return (static_cast<int>(strength) + 1) / 6.0;
}

}  // namespace

// --- StrengthMeter ---

StrengthMeter::StrengthMeter(QWidget* parent) : QWidget(parent) {
    setFixedHeight(8);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    fill_ = new QVariantAnimation(this);
    connect(fill_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        shown_ = value.toReal();
        update();
    });
}

void StrengthMeter::setLevel(qreal fraction, const QColor& colour, bool animate) {
    target_ = std::clamp<qreal>(fraction, 0, 1);
    colour_ = colour;
    fill_->stop();
    if (animate && motion::enabled() && isVisible()) {
        fill_->setDuration(motion::kNormal);
        fill_->setEasingCurve(motion::easing());
        fill_->setStartValue(0.0);
        fill_->setEndValue(target_);
        fill_->start();
    } else {
        shown_ = target_;
        update();
    }
}

void StrengthMeter::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF track(0, 0, width(), height());
    const qreal radius = height() / 2.0;
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(palette::kBgCard));
    painter.drawRoundedRect(track, radius, radius);
    if (shown_ > 0) {
        painter.setBrush(colour_);
        painter.drawRoundedRect(QRectF(0, 0, std::max<qreal>(height(), width() * shown_), height()), radius, radius);
    }
}

// --- SecurityTab ---

SecurityTab::SecurityTab(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 2, 4, 2);
    layout->setSpacing(10);

    // Strength
    FieldCard strength = makeFieldCard("shield-check", Text::tr("Password strength"), this);
    strengthWord_ = new QLabel(strength.frame);
    strengthWord_->setObjectName("fieldValue");
    meter_ = new StrengthMeter(strength.frame);
    strengthHint_ = wrapped(strength.frame, "hint");
    strength.values->addWidget(strengthWord_);
    strength.values->addSpacing(2);
    strength.values->addWidget(meter_);
    strength.values->addWidget(strengthHint_);
    layout->addWidget(strength.frame);

    // Reuse
    FieldCard reuse = makeFieldCard("repeat", Text::tr("Reuse"), this);
    reuseText_ = wrapped(reuse.frame);
    reuseList_ = new QWidget(reuse.frame);
    reuseLayout_ = new QVBoxLayout(reuseList_);
    reuseLayout_->setContentsMargins(0, 2, 0, 0);
    reuseLayout_->setSpacing(2);
    reuse.values->addWidget(reuseText_);
    reuse.values->addWidget(reuseList_);
    layout->addWidget(reuse.frame);

    // Age
    FieldCard age = makeFieldCard("clock", Text::tr("Password age"), this);
    ageText_ = wrapped(age.frame);
    ageHint_ = wrapped(age.frame, "hint");
    age.values->addWidget(ageText_);
    age.values->addWidget(ageHint_);
    layout->addWidget(age.frame);

    // Website
    FieldCard site = makeFieldCard("globe", Text::tr("Website connection"), this);
    siteText_ = wrapped(site.frame);
    site.values->addWidget(siteText_);
    layout->addWidget(site.frame);

    // What to do
    FieldCard todo = makeFieldCard("lock-keyhole", Text::tr("What to do"), this);
    auto* todoLine = new QHBoxLayout;
    todoLine->setSpacing(8);
    todoIcon_ = new QLabel(todo.frame);
    todoText_ = wrapped(todo.frame);
    todoLine->addWidget(todoIcon_, 0, Qt::AlignTop);
    todoLine->addWidget(todoText_, 1);
    todo.values->addLayout(todoLine);
    changePassword_ = new QPushButton(icon("rotate-ccw-key", QColor(palette::kTextOnAccent), 16), Text::tr("Change password"),
                                      todo.frame);
    changePassword_->setObjectName("primaryButton");
    changePassword_->setProperty("small", true);
    changePassword_->setCursor(Qt::PointingHandCursor);
    changePassword_->setToolTip(Text::tr("Opens the editor, where the generator can make a strong new password"));
    connect(changePassword_, &QPushButton::clicked, this, &SecurityTab::changePasswordRequested);
    auto* buttonLine = new QHBoxLayout;
    buttonLine->addWidget(changePassword_);
    buttonLine->addStretch(1);
    todo.values->addSpacing(4);
    todo.values->addLayout(buttonLine);
    layout->addWidget(todo.frame);
    layout->addStretch(1);
}

void SecurityTab::showSecurity(const core::CredentialSecurity& s,
                               const std::vector<std::pair<std::int64_t, QString>>& reusedWith, bool checking,
                               bool animate) {
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    QStringList todo;

    // Strength
    if (!s.has_password) {
        strengthWord_->setText(Text::tr("No password stored"));
        setTone(strengthWord_, "");
        meter_->setLevel(0, QColor(palette::kTextDisabled), false);
        strengthHint_->setText(Text::tr("Add one with Edit, or let the generator make one."));
        todo << Text::tr("Add a password.");
    } else if (s.unreadable) {
        strengthWord_->setText(Text::tr("Can't be read"));
        setTone(strengthWord_, "bad");
        meter_->setLevel(0, QColor(palette::kDanger), false);
        strengthHint_->setText(Text::tr("This password could not be decrypted: the vault file may be damaged here. Restore "
                               "it from a backup, or set a new password."));
        todo << Text::tr("Restore this credential from a backup, or set a new password.");
    } else if (!s.checked) {
        strengthWord_->setText(checking ? Text::tr("Checking…") : QString(Text::tr("Not checked yet")));
        setTone(strengthWord_, "");
        meter_->setLevel(0, QColor(palette::kTextDisabled), false);
        strengthHint_->setText(Text::tr("VAULT checks each password on this PC, one at a time."));
    } else {
        strengthWord_->setText(strengthName(s.strength));
        setTone(strengthWord_, s.strength >= core::Strength::Strong ? "good"
                               : s.strength >= core::Strength::Good ? ""
                               : s.strength == core::Strength::Fair ? "warn"
                                                                    : "bad");
        meter_->setLevel(fractionOf(s.strength), strengthColor(s.strength), animate);
        strengthHint_->setText(s.strength >= core::Strength::Strong ? QString(Text::tr("Hard to guess: good."))
                               : s.strength == core::Strength::Good
                                   ? QString(Text::tr("Acceptable. A longer one, or a passphrase, would be stronger."))
                                   : QString(Text::tr("Easy to guess. Use the generator to make a long, random one.")));
        if (s.strength < core::Strength::Good) {
            todo << Text::tr("Change it to a stronger password.");
        }
    }

    // Reuse
    while (QLayoutItem* item = reuseLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (!s.has_password || s.unreadable) {
        reuseText_->setText(QString::fromUtf8("—"));
        setTone(reuseText_, "");
    } else if (reusedWith.empty()) {
        reuseText_->setText(checking && !s.checked ? Text::tr("Checking…")
                                                   : QString(Text::tr("Unique: no other credential uses this password.")));
        setTone(reuseText_, s.checked ? "good" : "");
    } else {
        reuseText_->setText(Text::tr("Also used by %n other credential(s). If one site leaks it, all of them are open:",
                                     nullptr, static_cast<int>(reusedWith.size())));
        setTone(reuseText_, "warn");
        for (const auto& [id, title] : reusedWith) {
            auto* link = new QPushButton(title.isEmpty() ? QString(Text::tr("(untitled)")) : title, reuseList_);
            link->setObjectName("securityLink");
            link->setCursor(Qt::PointingHandCursor);
            link->setToolTip(Text::tr("Open it"));
            connect(link, &QPushButton::clicked, this, [this, id = id] { emit openCredentialRequested(id); });
            reuseLayout_->addWidget(link, 0, Qt::AlignLeft);
        }
        todo << Text::tr("Give it a password of its own.");
    }
    reuseList_->setVisible(!reusedWith.empty());

    // Age
    if (!s.has_password) {
        ageText_->setText(QString::fromUtf8("—"));
        ageHint_->hide();
        setTone(ageText_, "");
    } else {
        ageText_->setText(QString(Text::tr("Set %1 (%2)"))
                              .arg(timeAgo(s.password_set_at, now),
                                   formatTime(s.password_set_at)));
        setTone(ageText_, s.old ? "warn" : "");
        ageHint_->setText(Text::tr("Over a year old. Changing passwords now and then limits what an old leak can do."));
        ageHint_->setVisible(s.old);
        if (s.old) {
            todo << Text::tr("Change it: it is over a year old.");
        }
    }

    // Website
    switch (s.site) {
        case core::SiteSafety::None:
            siteText_->setText(Text::tr("No website saved."));
            setTone(siteText_, "");
            break;
        case core::SiteSafety::Secure:
            siteText_->setText(Text::tr("Secure (https): what you send to the site is encrypted on the way."));
            setTone(siteText_, "good");
            break;
        case core::SiteSafety::NotSecure:
            siteText_->setText(Text::tr("Not secure (http): what you type there can be read on the way. Use the https address "
                               "if the site has one."));
            setTone(siteText_, "warn");
            todo << "Change the website to its https:// address, if the site has one.";
            break;
        case core::SiteSafety::Unknown:
            siteText_->setText("The address doesn't start with https://, so VAULT can't tell how it's reached.");
            setTone(siteText_, "");
            break;
    }

    // What to do
    const bool fine = todo.isEmpty() && s.checked;
    todoIcon_->setPixmap(iconPixmap(fine ? "circle-check" : todo.isEmpty() ? "clock" : "circle-exclamation-point",
                                    QColor(fine ? palette::kSuccess : todo.isEmpty() ? palette::kTextMuted
                                                                                     : palette::kWarning),
                                    18));
    todoText_->setText(fine ? QString(Text::tr("Nothing to do: this credential looks good."))
                       : todo.isEmpty() ? Text::tr("Waiting for the check…")
                                        : QString::fromUtf8("• ") + todo.join(QString::fromUtf8("\n• ")));
    const bool passwordWork = s.has_password && (s.unreadable || !s.reused_with.empty() || s.old ||
                                                 (s.checked && s.strength < core::Strength::Good));
    changePassword_->setVisible(passwordWork || !s.has_password);
    changePassword_->setText(s.has_password ? Text::tr("Change password") : Text::tr("Add password"));
}

void SecurityTab::clear() {
    for (QLabel* label : {strengthWord_, strengthHint_, reuseText_, ageText_, siteText_, todoText_}) {
        label->clear();
    }
    todoIcon_->clear();
    meter_->setLevel(0, QColor(palette::kTextDisabled), false);
    while (QLayoutItem* item = reuseLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

}  // namespace vault::ui
