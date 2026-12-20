// The click guard of the two screens of this module that confirm a time (the proposal panel and the time tab): the app's one rule, as in
// app/integration/usb_prompt.h and app/place_confirm/confirm_overlay.h (a constant shared by all four is for 1.0.4). An answer that confirms a time is
// ignored for kClickGuardMs after what it answers has changed under the operator's eyes (the panel opens or takes a newer proposal over; the tab reads a
// time that moved or a screen that changed shape).
#pragma once

#include <cstdint>
#include <functional>

#include <QElapsedTimer>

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
    static QElapsedTimer t;
    if (!t.isValid()) t.start();
    return t.elapsed();
}

/// A test seam; empty restores the real clock.
inline void setClock(std::function<std::int64_t()> clock) { clockRef() = std::move(clock); }

}  // namespace guard
}  // namespace mithnah::settings
