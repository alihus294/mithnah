#include "shell/screens.h"

#include <algorithm>

namespace mithnah::shell::screens {

namespace {

std::int64_t area(const Rect& r) { return std::int64_t{r.width} * r.height; }

/// The larger one; of two equal ones the one further left, then further up, so that the order Windows lists them in does not matter.
bool before(const Rect& a, const Rect& b) {
    if (area(a) != area(b)) return area(a) > area(b);
    return a.x != b.x ? a.x < b.x : a.y < b.y;
}

}  // namespace

Arrangement arrange(const std::vector<Screen>& screens, bool swapped) {
    std::vector<Rect> places;
    std::optional<Rect> primary, builtIn;
    for (const Screen& s : screens) {
        if (s.geometry.width <= 0 || s.geometry.height <= 0) continue;
        if (s.primary && !primary) primary = s.geometry;
        if (s.builtIn && !builtIn) builtIn = s.geometry;
        if (std::find(places.begin(), places.end(), s.geometry) == places.end()) places.push_back(s.geometry);   // two of the same place show one picture
    }
    if (places.empty()) return {};
    if (!primary) primary = places.front();
    const Rect mine = builtIn.value_or(*primary);   // the operator's
    std::optional<Rect> other;
    for (const Rect& r : places)
        if (r != mine && (!other || before(r, *other))) other = r;
    if (!other) return {mine, std::nullopt};
    return swapped ? Arrangement{mine, other} : Arrangement{*other, mine};
}

std::optional<std::int64_t> Settling::noted(const Arrangement& inUse, const Arrangement& seen, std::int64_t nowMs) {
    if (seen == inUse) {   // back to what it was: a cable that was touched, a resolution tried and taken back
        pending_.reset();
        return std::nullopt;
    }
    pending_ = seen;
    sinceMs_ = nowMs;   // every word of Windows starts it anew, also one that says the same: it is not done yet
    return kSettleMs;
}

std::optional<Arrangement> Settling::settled(const Arrangement& inUse, const Arrangement& seen, std::int64_t nowMs) {
    if (!pending_) return std::nullopt;
    if (seen == inUse) {
        pending_.reset();
        return std::nullopt;
    }
    if (seen != *pending_) {
        noted(inUse, seen, nowMs);
        return std::nullopt;
    }
    if (nowMs - sinceMs_ < kSettleMs) return std::nullopt;
    pending_.reset();
    return seen;
}

std::int64_t Settling::waitMs(std::int64_t nowMs) const {
    return pending_ ? std::max<std::int64_t>(0, kSettleMs - (nowMs - sinceMs_)) : -1;
}

}  // namespace mithnah::shell::screens
