// When the announcement banner is on screen (the ONE predicate the layout and the painter both use; old defect 4 was two predicates with
// different defaults). Rules from the old AnnouncementBanner: visible when the feature is on and the text has something to show; the x button
// hides it until the text changes; with auto-hide seconds > 0 it hides itself after that long, the countdown pausing while the pointer
// is over it. Time is passed in (a monotonic millisecond count), never read here.
#pragma once

#include <QString>

#include <optional>

namespace mithnah::wall {

class AnnouncementBanner {
public:
    /// Applies the config. Changed text (or the feature switched on, or another auto-hide time) shows the banner again and restarts the
    /// auto-hide countdown.
    void configure(bool enabled, const QString& text, int autoHideSeconds, qint64 nowMs);

    bool visible() const { return enabled_ && !text_.isEmpty() && !dismissed_ && !autoHidden_; }
    const QString& text() const { return text_; }
    int autoHideSeconds() const { return autoHideSeconds_; }

    /// The x button.
    void dismiss() { dismissed_ = true; }
    /// Pointer over the banner: the auto-hide countdown stops; away: it continues with what was left.
    void setPaused(bool paused, qint64 nowMs);
    bool paused() const { return pausedRemainingMs_.has_value(); }

    /// Milliseconds until the auto-hide is due (nullopt: none pending or paused).
    std::optional<qint64> hideInMs(qint64 nowMs) const;
    /// Hides the banner when its time has come. True when this call hid it.
    bool onTime(qint64 nowMs);

private:
    bool enabled_ = false;
    QString text_;
    int autoHideSeconds_ = 0;
    bool dismissed_ = false;
    bool autoHidden_ = false;
    std::optional<qint64> deadlineMs_;
    std::optional<qint64> pausedRemainingMs_;
};

}  // namespace mithnah::wall
