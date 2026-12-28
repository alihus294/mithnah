#include "wall/wall_widget.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <memory>

#include "shell/floating_menu.h"
#include "shell/main_window.h"
#include "wall/wall_turns.h"

namespace mithnah::wall {

QImage loadLogo(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || info.size() <= 0 || info.size() > 4 * 1024 * 1024) return QImage();
    QImageReader reader(path);
    reader.setAutoTransform(false);
    const QSize sz = reader.size();
    if (!sz.isValid() || sz.width() > 4096 || sz.height() > 4096 || sz.width() < 1 || sz.height() < 1) return QImage();
    QImage img = reader.read();
    if (img.isNull()) return QImage();
    return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

WallWidget::WallWidget(WallController* controller, theme::ThemeController* theme, const QString& logoPath, QWidget* parent)
    : QWidget(parent), controller_(controller), theme_(theme), logoPath_(logoPath) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    mono_ = [timer] { return timer->elapsed(); };
    pageTimer_.setInterval(static_cast<int>(kAnnouncementPageMs));
    pageTimer_.setTimerType(Qt::CoarseTimer);
    connect(&pageTimer_, &QTimer::timeout, this, &WallWidget::turnPage);
    hideTimer_.setSingleShot(true);
    connect(&hideTimer_, &QTimer::timeout, this, &WallWidget::onHideDue);
    connect(theme_, &theme::ThemeController::changed, this, [this] {
        painter_.invalidate();
        relayout();
        syncBannerTimers();   // another text size cuts an announcement into other pages
        update();
    });
    connect(controller_, &WallController::changed, this, &WallWidget::onState);
    connect(controller_, &WallController::configApplied, this, &WallWidget::reloadLogoIfChanged);
    logo_ = loadLogo(logoPath_);
    if (!logo_.isNull()) {
        const QFileInfo fi(logoPath_);
        logoStamp_ = fi.lastModified().toMSecsSinceEpoch();
        logoSize_ = fi.size();
        painter_.setLogo(logo_);
    }
    const WallState& s = controller_->state();
    banner_.configure(s.bannerEnabled, s.announcement, s.announcementHideSeconds, mono_());
    relayout();
    syncBannerTimers();
}

LayoutInput WallWidget::layoutInput() const {
    LayoutInput in = layoutInputFor(controller_->state(), size().isEmpty() ? QSize(1920, 1080) : size(), theme_->textScale(), banner_.visible(), !logo_.isNull());
    if (!logo_.isNull()) in.logoAspect = static_cast<double>(logo_.width()) / logo_.height();
    return in;
}

void WallWidget::relayout() {
    input_ = layoutInput();
    layout_ = painter_.layoutFor(input_, banner_.text());
    styleMenu();
}

void WallWidget::styleMenu() {
    // the shell knows nothing of the wall's looks: it is told the colour that reads on this plate
    if (auto* window = qobject_cast<shell::MainWindow*>(this->window())) window->menu()->setLabelColor(wallPalette(controller_->state().look).soft);
}

BannerFrame WallWidget::bannerFrame() const {
    BannerFrame f;
    f.visible = banner_.visible();
    f.text = banner_.text();
    f.page = page_;
    f.closeHovered = hoverClose_;
    return f;
}

bool WallWidget::announcementShown() const { return bottomLineOf(controller_->state(), banner_.visible()) == BottomLine::Announcement; }

int WallWidget::announcementPages() {
    if (!banner_.visible()) return 0;
    LayoutInput in = input_;
    in.announcementLines = 1;
    const Slot line = computeLayout(in).bottomLine;
    return painter_.announcement(banner_.text(), line.box.width(), line.px, in.announcementMaxLines()).pages();
}

void WallWidget::resizeEvent(QResizeEvent*) {
    painter_.invalidate();
    relayout();
    syncBannerTimers();
}

void WallWidget::syncBannerTimers() {
    // its time counts only while it is on the wall: an event, today's or the coming one, has every other minute of the line, and the pointer on it holds it
    // and nothing of it is seen under another screen (a dua of forty minutes would use it all up)
    auto* window = qobject_cast<shell::MainWindow*>(this->window());
    const bool covered = window && window->overlays() && (window->twoScreens() ? window->overlays()->topOnWall() != nullptr : window->overlays()->count() > 0);   // a panel on the operator's screen covers nothing here
    const bool held = hoverBanner_ || covered || !announcementShown();
    // its last moment is not kept for its next minute: a time of whole minutes runs out just as the turn changes, and it would come back for an instant a
    // minute later, saying "on" to the settings until then
    const auto left = banner_.hideInMs(mono_());
    const bool ending = held && !hoverBanner_ && !covered && left && *left < 1000;
    banner_.setPaused(held && !ending, mono_());
    if (!held) {
        if (announcementPages() > 1) {
            if (!pageTimer_.isActive()) pageTimer_.start();
        } else {
            pageTimer_.stop();
            page_ = 0;
        }
    } else {
        pageTimer_.stop();
    }
    const auto due = banner_.hideInMs(mono_());
    if (due) hideTimer_.start(static_cast<int>(std::min<qint64>(*due + 1, 3600000 + 1000)));
    else hideTimer_.stop();
}

void WallWidget::turnPage() {
    const int pages = announcementPages();
    page_ = pages > 1 ? (page_ + 1) % pages : 0;
    if (page_ == 0) allPagesShown_ = true;
    if (!layout_.bottom.isEmpty()) update(layout_.bottom.toAlignedRect());
}

void WallWidget::onHideDue() {
    if (!allPagesShown_ && announcementPages() > 1) {   // it does not end before its last page was read
        hideTimer_.start(static_cast<int>(kAnnouncementPageMs));
        return;
    }
    if (banner_.onTime(mono_())) {
        const QString text = banner_.text();   // a copy: the change that follows comes back through onState() at once
        relayout();
        syncBannerTimers();
        update();
        emit announcementEnded(text);   // last: the wall is as it stays, whether or not the settings can be saved
    } else {
        syncBannerTimers();
    }
}

void WallWidget::onState(unsigned groups) {
    const WallState& s = controller_->state();
    const bool bannerBefore = banner_.visible();
    if (groups & kGroupBanner) {
        banner_.configure(s.bannerEnabled, s.announcement, s.announcementHideSeconds, mono_());
        page_ = 0;
        allPagesShown_ = false;
    }
    if (groups & kGroupLook) styleMenu();
    const bool relayoutNeeded = (groups & kGroupBanner) || layoutInput() != input_;
    if (relayoutNeeded) relayout();
    if (relayoutNeeded || bannerBefore != banner_.visible() || (groups & kGroupEvent)) syncBannerTimers();
    if (relayoutNeeded || (groups & (kGroupLook | kGroupBanner))) {
        update();
        return;
    }
    auto add = [this](const QRectF& r) {
        if (!r.isEmpty()) update(r.adjusted(-3, -3, 3, 3).toAlignedRect());
    };
    // a notice that comes or goes changes the layout; here only its words can have changed
    if (groups & kGroupMasthead) {
        add(layout_.mosque.box);
        add(layout_.notice.box);
    }
    if (groups & kGroupDates) add(layout_.date.box.united(layout_.gregorian.box));
    if (groups & kGroupClock) add(layout_.clock.box);   // its box holds the drift
    if (groups & (kGroupRow | kGroupNextBlock)) add(layout_.prayerRow);
    else if (groups & kGroupCountdown) add(layout_.remaining.box);
    if (groups & kGroupEvent) {
        add(layout_.bottom);
        if (hoverClose_ && !announcementShown()) hoverClose_ = false;
    }
}

void WallWidget::paintEvent(QPaintEvent* event) {
    QPainter p(this);
    p.setClipRegion(event->region());
    painter_.paint(&p, controller_->state(), layout_, bannerFrame());
}

void WallWidget::setHover(bool inside, bool onClose) {
    if (inside != hoverBanner_) {
        hoverBanner_ = inside;
        syncBannerTimers();
    }
    if (onClose != hoverClose_) {
        hoverClose_ = onClose;
        update(layout_.bottomClose.toAlignedRect());
    }
}

void WallWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!announcementShown()) return setHover(false, false);
    const QPointF pos = event->localPos();
    setHover(layout_.bottom.contains(pos), layout_.bottomClose.contains(pos));
}

void WallWidget::leaveEvent(QEvent*) { setHover(false, false); }

void WallWidget::showEvent(QShowEvent*) {
    // The wall sits under the main window's screens: when one closes (the settings, where the logo is chosen) look at logo.png once.
    // One stat of one file per closed screen; no timer.
    if (overlaysWatched_) return;
    if (auto* window = qobject_cast<shell::MainWindow*>(this->window())) {
        overlaysWatched_ = true;
        styleMenu();   // the widget stands in its window only now
        connect(window->overlays(), &shell::OverlayManager::closed, this, [this](const QString&) {
            reloadLogoIfChanged();
            syncBannerTimers();
        });
        connect(window->overlays(), &shell::OverlayManager::opened, this, [this](const QString&) { syncBannerTimers(); });
        syncBannerTimers();
    }
}

void WallWidget::mousePressEvent(QMouseEvent* event) {
    if (announcementShown() && layout_.bottomClose.contains(event->localPos())) {
        banner_.dismiss();
        hoverBanner_ = false;
        hoverClose_ = false;
        relayout();
        syncBannerTimers();
        update();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void WallWidget::reloadLogoIfChanged() {
    const QFileInfo fi(logoPath_);
    const qint64 stamp = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : -1;
    const qint64 sz = fi.exists() ? fi.size() : -1;
    if (stamp == logoStamp_ && sz == logoSize_) return;
    logoStamp_ = stamp;
    logoSize_ = sz;
    logo_ = loadLogo(logoPath_);
    painter_.setLogo(logo_);
    relayout();
    update();
}

}  // namespace mithnah::wall
