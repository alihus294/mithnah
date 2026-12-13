#include "wall/wall_state.h"

namespace mithnah::wall {

unsigned changedGroups(const WallState& a, const WallState& b) {
    unsigned g = kGroupNone;
    if (a.mosqueName != b.mosqueName || a.locationName != b.locationName || a.defaultLocation != b.defaultLocation || a.timeWarning != b.timeWarning ||
        a.restoreWarning != b.restoreWarning)
        g |= kGroupMasthead;
    if (a.hijri != b.hijri || a.gregorian != b.gregorian) g |= kGroupDates;
    if (a.clockTime != b.clockTime || a.clockSuffix != b.clockSuffix) g |= kGroupClock;
    if (a.drift != b.drift) g |= kGroupClock | kGroupNextBlock | kGroupCountdown;   // the whole clock zone moves
    if (a.hasNext != b.hasNext || a.nextName != b.nextName || a.nextTime != b.nextTime) g |= kGroupNextBlock;
    if (a.countdown != b.countdown) g |= kGroupCountdown;
    if (a.prayers != b.prayers || a.cells != b.cells) g |= kGroupRow;
    if (a.hasEvent != b.hasEvent || !(a.event == b.event)) g |= kGroupEvent;
    if (a.occasion != b.occasion) g |= kGroupLook;
    if (a.bannerEnabled != b.bannerEnabled || a.announcement != b.announcement || a.announcementHideSeconds != b.announcementHideSeconds)
        g |= kGroupBanner;
    if (a.twelveHour != b.twelveHour) g |= kGroupClock | kGroupRow | kGroupNextBlock;
    return g;
}

LayoutInput layoutInputFor(const WallState& s, const QSize& size, double textScale, bool bannerVisible, bool hasLogo) {
    LayoutInput in;
    in.size = size;
    in.textScale = textScale;
    in.bannerVisible = bannerVisible;
    in.hasLogo = hasLogo;
    in.hasLocation = !s.locationName.isEmpty();
    in.defaultLocationWarning = s.defaultLocation;
    in.timeWarning = s.timeWarning != TimeWarning::None;
    in.restoreWarning = s.restoreWarning;
    in.hasEvent = s.hasEvent;
    in.prayersAvailable = s.prayers == PrayerAvailability::Available;
    in.hasNext = s.hasNext;
    return in;
}

}  // namespace mithnah::wall
