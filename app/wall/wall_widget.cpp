#include "wall/wall_widget.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>

#include "shell/main_window.h"
#include "wall/wall_format.h"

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

namespace {
bool sameInput(const LayoutInput& a, const LayoutInput& b) {
    return a.size == b.size && a.textScale == b.textScale && a.bannerVisible == b.bannerVisible && a.hasLogo == b.hasLogo &&
           a.hasLocation == b.hasLocation && a.restoreWarning == b.restoreWarning && a.restoreIncomplete == b.restoreIncomplete && a.updateNotice == b.updateNotice && a.securityFile == b.securityFile && a.defaultLocationWarning == b.defaultLocationWarning && a.timeWarning == b.timeWarning &&
           a.hasEvent == b.hasEvent && a.eventToday == b.eventToday && a.prayersAvailable == b.prayersAvailable && a.hasNext == b.hasNext &&
           a.clockMinDesignPx == b.clockMinDesignPx && a.clockEmergencyDesignPx == b.clockEmergencyDesignPx;   // eventToday: ruling 864 (6)
}
}  // namespace

WallWidget::WallWidget(WallController* controller, theme::ThemeController* theme, const QString& logoPath, QWidget* parent)
    : QWidget(parent), controller_(controller), theme_(theme), logoPath_(logoPath) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    mono_ = [timer] { return timer->elapsed(); };
    marqueeTimer_.setInterval(40);
    marqueeTimer_.setTimerType(Qt::CoarseTimer);
    connect(&marqueeTimer_, &QTimer::timeout, this, &WallWidget::onMarqueeTick);
    hideTimer_.setSingleShot(true);
    connect(&hideTimer_, &QTimer::timeout, this, &WallWidget::onHideDue);
    connect(theme_, &theme::ThemeController::changed, this, [this] {
        painter_.invalidate();
        relayout();
        syncBannerTimers();   // another text size: the announcement may fit now, or no longer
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
    layout_ = computeLayout(layoutInput());
    input_ = layoutInput();
    syncBannerTimers();
}

LayoutInput WallWidget::layoutInput() const {
    return layoutInputFor(controller_->state(), size().isEmpty() ? QSize(1920, 1080) : size(), theme_->textScale(), banner_.visible(), !logo_.isNull());
}

void WallWidget::relayout() {
    input_ = layoutInput();
    layout_ = computeLayout(input_);
    zoneChanged_ = true;
}

QRectF WallWidget::clockOnScreen() {
    const WallState& s = controller_->state();
    return painter_.clockArea(s, layout_, theme_->textScale()).translated(s.drift.x() * layout_.unit, s.drift.y() * layout_.unit);
}

QRectF WallWidget::lineOnScreen() {
    const WallState& s = controller_->state();
    return painter_.nextLineArea(s, layout_, theme_->textScale());
}

BannerFrame WallWidget::bannerFrame() const {
    BannerFrame f;
    f.visible = banner_.visible();
    f.text = banner_.text();
    f.closeHovered = hoverClose_;
    if (f.visible) {
        const double cycleMs = marqueeSeconds(f.text.size()) * 1000.0;
        const qint64 elapsed = mono_() - marqueeStartMs_;
        f.phase = std::fmod(static_cast<double>(elapsed), cycleMs) / cycleMs;
    }
    return f;
}

void WallWidget::resizeEvent(QResizeEvent*) {
    painter_.invalidate();
    relayout();
    syncBannerTimers();
}

void WallWidget::setPhonePaired(bool paired) {
    painter_.setPhonePaired(paired);
    if (!layout_.timeWarning.isEmpty()) update(layout_.timeWarning.toAlignedRect());
}

void WallWidget::syncBannerTimers() {
    if (banner_.visible() && !banner_.paused() && !painter_.bannerFits(banner_.text(), layout_)) {   // a text that fits stands still: no timer (W-8)
        if (!marqueeTimer_.isActive()) {
            marqueeStartMs_ = mono_();
            marqueeTimer_.start();
        }
    } else {
        marqueeTimer_.stop();
    }
    const auto due = banner_.hideInMs(mono_());
    if (due) hideTimer_.start(static_cast<int>(std::min<qint64>(*due + 1, 3600000 + 1000)));
    else hideTimer_.stop();
}

void WallWidget::onMarqueeTick() {
    if (!layout_.bannerText.isEmpty()) update(layout_.bannerText.toAlignedRect());
}

void WallWidget::onHideDue() {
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
    if (groups & kGroupBanner) banner_.configure(s.bannerEnabled, s.announcement, s.announcementHideSeconds, mono_());
    const LayoutInput in = layoutInput();
    const bool relayoutNeeded = !sameInput(in, input_);
    if (relayoutNeeded) relayout();
    if (relayoutNeeded || bannerBefore != banner_.visible() || (groups & kGroupBanner)) syncBannerTimers();
    if (relayoutNeeded || (groups & (kGroupLook | kGroupBanner))) {
        zoneChanged_ = true;   // the clock and the line may have changed with it: where they are painted is noted anew
        update();
        return;
    }
    auto add = [this](const QRectF& r) {
        if (!r.isEmpty()) update(r.adjusted(-3, -3, 3, 3).toAlignedRect());
    };
    if (groups & kGroupMasthead) add(layout_.masthead.united(layout_.location).united(layout_.restoreWarning).united(layout_.defaultWarning).united(layout_.timeWarning));
    if (groups & kGroupDates) add(layout_.dates);
    // the clock and the line apart, each where it was (the drift moves the digits almost every minute) and where it is now: never the zone's empty sides
    if (groups & kGroupClock) {
        add(clockPainted_);
        add(clockOnScreen());
    }
    if (groups & (kGroupNextBlock | kGroupCountdown)) {
        add(linePainted_);
        add(lineOnScreen());
    }
    if (groups & (kGroupClock | kGroupNextBlock | kGroupCountdown)) zoneChanged_ = true;
    // the highlighted cell's glow reaches 8 design px outside its cell and the cell's border half its width more: repaint a margin
    if (groups & kGroupRow) {
        const double halo = kRowHaloDesignPx * layout_.unit;
        add(layout_.prayerRow.adjusted(-halo, -halo, halo, halo));
    }
    if (groups & kGroupEvent) add(layout_.eventStrip);
}

void WallWidget::paintEvent(QPaintEvent* event) {
    QPainter p(this);
    p.setClipRegion(event->region());
    painter_.paint(&p, controller_->state(), layout_, theme_->palette(), theme_->textScale(), bannerFrame());
    if (zoneChanged_) {   // every change of the zone asked for both places, so what is on the screen now is the state's
        zoneChanged_ = false;
        clockPainted_ = clockOnScreen();
        linePainted_ = lineOnScreen();
    }
}

void WallWidget::setHover(bool inside, bool onClose) {
    if (inside != hoverBanner_) {
        hoverBanner_ = inside;
        banner_.setPaused(inside, mono_());
        syncBannerTimers();
    }
    if (onClose != hoverClose_) {
        hoverClose_ = onClose;
        update(layout_.bannerClose.toAlignedRect());
    }
}

void WallWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!banner_.visible()) return setHover(false, false);
    const QPointF pos = event->localPos();
    setHover(layout_.banner.contains(pos), layout_.bannerClose.contains(pos));
}

void WallWidget::leaveEvent(QEvent*) { setHover(false, false); }

void WallWidget::showEvent(QShowEvent*) {
    // The wall sits under the main window's screens: when one closes (the settings, where the logo is chosen) look at logo.png once.
    // One stat of one file per closed screen; no timer.
    if (overlaysWatched_) return;
    if (auto* window = qobject_cast<shell::MainWindow*>(this->window())) {
        overlaysWatched_ = true;
        connect(window->overlays(), &shell::OverlayManager::closed, this, [this](const QString&) { reloadLogoIfChanged(); });
    }
}

void WallWidget::mousePressEvent(QMouseEvent* event) {
    if (banner_.visible() && layout_.bannerClose.contains(event->localPos())) {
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
