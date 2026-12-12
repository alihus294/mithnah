#include "wall/announcement.h"

#include <algorithm>

namespace mithnah::wall {

void AnnouncementBanner::configure(bool enabled, const QString& text, int autoHideSeconds, qint64 nowMs) {
    const QString trimmed = text.trimmed();
    const bool restart = trimmed != text_ || (enabled && !enabled_) || autoHideSeconds != autoHideSeconds_;
    enabled_ = enabled;
    text_ = trimmed;
    autoHideSeconds_ = autoHideSeconds;
    if (!restart) return;
    dismissed_ = false;
    autoHidden_ = false;
    pausedRemainingMs_.reset();
    if (autoHideSeconds > 0) deadlineMs_ = nowMs + static_cast<qint64>(autoHideSeconds) * 1000;
    else deadlineMs_.reset();
}

void AnnouncementBanner::setPaused(bool paused, qint64 nowMs) {
    if (paused && !pausedRemainingMs_ && deadlineMs_) {
        pausedRemainingMs_ = std::max<qint64>(0, *deadlineMs_ - nowMs);
    } else if (!paused && pausedRemainingMs_) {
        deadlineMs_ = nowMs + *pausedRemainingMs_;
        pausedRemainingMs_.reset();
    }
}

std::optional<qint64> AnnouncementBanner::hideInMs(qint64 nowMs) const {
    if (!visible() || !deadlineMs_ || pausedRemainingMs_) return std::nullopt;
    return std::max<qint64>(0, *deadlineMs_ - nowMs);
}

bool AnnouncementBanner::onTime(qint64 nowMs) {
    if (!visible() || !deadlineMs_ || pausedRemainingMs_ || nowMs < *deadlineMs_) return false;
    autoHidden_ = true;
    return true;
}

}  // namespace mithnah::wall
