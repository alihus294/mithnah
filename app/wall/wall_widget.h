// The wall widget: the base layer of the main window. Thin by design: the content is the controller's WallState, the geometry is
// computeLayout, the drawing is WallPainter; this class connects them, keeps the announcement banner's timers and the logo, and turns
// state changes into the smallest repaint (only the rectangles whose content changed, so an idle wall repaints once a minute and a
// countdown second repaints one pill).
//
// Timers: the controller's one single-shot; and only while a banner is visible, a 25 fps marquee timer and one single-shot for the
// auto-hide. Nothing else wakes the wall.
#pragma once

#include <QImage>
#include <QTimer>
#include <QWidget>

#include <functional>

#include "theme/theme_controller.h"
#include "wall/announcement.h"
#include "wall/wall_controller.h"
#include "wall/wall_layout.h"
#include "wall/wall_painter.h"

namespace mithnah::wall {

class WallWidget : public QWidget {
    Q_OBJECT
public:
    /// The warning row "the settings were restored" (WallController::setRestoreWarning); for the code that only holds the wall as a QWidget.
    void setRestoreWarning(bool on) { controller_->setRestoreWarning(on); }
    WallController* controller() const { return controller_; }
    WallWidget(WallController* controller, theme::ThemeController* theme, const QString& logoPath, QWidget* parent = nullptr);

    const WallLayout& layout() const { return layout_; }
    WallPainter& painter() { return painter_; }
    AnnouncementBanner& banner() { return banner_; }
    /// A monotonic millisecond source for the marquee and the auto-hide (default: QElapsedTimer since construction). Tests inject theirs.
    void setMonotonic(std::function<qint64()> now) { mono_ = std::move(now); }
    /// Whether a phone is paired: the row "the clock is not set" sends nobody to a phone when there is none (E Missed 3).
    void setPhonePaired(bool paired);
    bool marqueeRunning() const { return marqueeTimer_.isActive(); }
    int autoHideDelayMs() const { return hideTimer_.isActive() ? hideTimer_.interval() : -1; }
    /// Re-reads logo.png when it changed on disk (size or time stamp). Called after every config change, and whenever a screen above the
    /// wall closes (saving or removing the logo in the settings changes no config key, so nothing else would tell the wall).
    void reloadLogoIfChanged();
    bool hasLogo() const { return !logo_.isNull(); }
    /// What a paint of the whole widget would draw, for tests (the widget's own paintEvent does the same into the screen).
    BannerFrame bannerFrame() const;

signals:
    /// The announcement `text` has been on the wall for the time it was given and is hidden now. Not for the close button: that hides it for this run only,
    /// and anyone can press it, so it changes no setting. app/integration switches the announcement off (ConfigStore::endAnnouncement).
    void announcementEnded(const QString& text);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void onState(unsigned groups);
    LayoutInput layoutInput() const;
    void relayout();
    void syncBannerTimers();
    void onHideDue();
    void onMarqueeTick();
    /// What the clock and the large line cover on the screen for the current state and drift.
    QRectF clockOnScreen();
    QRectF lineOnScreen();
    void setHover(bool inside, bool onClose);

    WallController* controller_;
    theme::ThemeController* theme_;
    QString logoPath_;
    QImage logo_;
    qint64 logoStamp_ = -1;
    qint64 logoSize_ = -1;
    WallLayout layout_;
    LayoutInput input_;
    WallPainter painter_;
    QRectF clockPainted_;       ///< what the last paint of the clock and of the line covered: a change repaints it and where they are now
    QRectF linePainted_;
    bool zoneChanged_ = true;   ///< the clock or the line changed since the last paint
    AnnouncementBanner banner_;
    QTimer marqueeTimer_;
    QTimer hideTimer_;
    std::function<qint64()> mono_;
    qint64 marqueeStartMs_ = 0;
    bool hoverBanner_ = false;
    bool hoverClose_ = false;
    bool overlaysWatched_ = false;
};

/// Loads a mosque logo: a PNG (or any Qt-readable image) of at most 4 MiB and 4096 x 4096; an empty image otherwise.
QImage loadLogo(const QString& path);

}  // namespace mithnah::wall
