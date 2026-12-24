// The one click guard of the app: a press is no answer to something the operator has not had under his eyes for kClickGuardMs. Where the screens differ
// (rulings 435, 735, 844, 890) the difference is an option of ClickGuard, never a second copy of the rule. No Qt.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace mithnah::settings {

inline constexpr int kClickGuardMs = 1000;

namespace guard {

inline std::function<std::int64_t()>& clockRef() {
    static std::function<std::int64_t()> clock;
    return clock;
}

/// Milliseconds on a steady scale: the real monotonic clock unless a test installed its own (setClock).
inline std::int64_t nowMs() {
    if (clockRef()) return clockRef()();
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/// A test seam; empty restores the real clock.
inline void setClock(std::function<std::int64_t()> clock) { clockRef() = std::move(clock); }

}  // namespace guard

class ClickGuard {
public:
    /// From when the second is counted. Every hold() counts again from its own moment.
    enum class Counts {
        FromHold,    ///< nothing waits until the first hold()
        FromOpening, ///< from the construction
        FromPaint,   ///< everything waits until painted(), then the second runs: a slow PC draws late
    };
    /// What a press on the answer that saves nothing («لا», «رجوع») does while the second runs.
    enum class SafeAnswer {
        Waits,
        WaitsAfterHold,   ///< answers at once on what has just opened, waits after a hold()
        Free,             ///< never waits
    };
    /// Ruling 890: whether a refused press on an answer that saves makes that answer wait a whole second again (the second press of a double click).
    enum class Refusal { StartsAgain, ChangesNothing };

    struct Options {
        Counts counts;
        SafeAnswer safe;
        Refusal refusal;
    };

    /// `clock`: milliseconds on a steady scale; empty = guard::nowMs.
    explicit ClickGuard(Options options, std::function<std::int64_t()> clock = {}) : options_(options), clock_(std::move(clock)) {
        if (options_.counts == Counts::FromOpening) sinceMs_ = now();
    }

    /// The content is on the screen: only the first call after the construction or renew() counts.
    void painted() {
        if (!unseen_) return;
        unseen_ = false;
        sinceMs_ = now();
    }
    /// Other content, not painted yet (Counts::FromPaint): everything waits for its first paint.
    void renew() {
        unseen_ = true;
        refusedMs_.reset();
    }
    /// Something changed or closed under the operator's eyes: the second runs again from now. Content not painted yet waits for its paint all the same.
    void hold() {
        heldOnce_ = true;
        if (!unseen_) sinceMs_ = now();
    }
    /// The second is running, or the content is not painted yet.
    bool held() const { return unseen_ || (sinceMs_ && now() - *sinceMs_ < kClickGuardMs); }

    /// A press comes too soon and answers nothing. `savesSomething`: it is the answer that changes something.
    bool refused(bool savesSomething) {
        if (!savesSomething) return options_.safe == SafeAnswer::Waits ? held() : options_.safe == SafeAnswer::WaitsAfterHold && heldOnce_ && held();
        if (!held() && !(refusedMs_ && now() - *refusedMs_ < kClickGuardMs)) return false;
        if (options_.refusal == Refusal::StartsAgain) refusedMs_ = now();
        return true;
    }

    /// Tests: another clock; the second runs from now on it.
    void setClock(std::function<std::int64_t()> clock) {
        clock_ = std::move(clock);
        sinceMs_ = now();
    }

private:
    std::int64_t now() const { return clock_ ? clock_() : guard::nowMs(); }

    Options options_;
    std::function<std::int64_t()> clock_;
    bool unseen_ = options_.counts == Counts::FromPaint;
    bool heldOnce_ = false;
    std::optional<std::int64_t> sinceMs_;     ///< from when the second runs; none: nothing waits
    std::optional<std::int64_t> refusedMs_;   ///< the last refused press on an answer that saves (Refusal::StartsAgain)
};

}  // namespace mithnah::settings
