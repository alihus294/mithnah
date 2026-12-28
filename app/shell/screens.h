// Which screen the worshippers see and which one the operator has (ruling 902). Plain C++, no Qt: the window hands in what Windows says, the tests a list of
// their own. Here the screens are only read; projector.h asks Windows to change them, on a press.
//
//   one screen, or two that show the same picture (duplicate): one window, on it, as always
//   two or more that extend the desktop: the operator's is the panel built into a laptop, and where there is none Windows' primary; the worshippers' the other (of several, the largest);
//   «تبديل الشاشتين» turns the two round
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mithnah::shell::screens {

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
    bool operator==(const Rect& o) const { return x == o.x && y == o.y && width == o.width && height == o.height; }
    bool operator!=(const Rect& o) const { return !(*this == o); }
};

struct Screen {
    std::string name;
    Rect geometry;
    bool primary = false;
    bool builtIn = false;   ///< the panel of a laptop
};

struct Arrangement {
    Rect wall;                  ///< the worshippers' screen; empty: Windows says of no screen
    std::optional<Rect> desk;   ///< the operator's screen; none: one window, and everything is on it
    bool operator==(const Arrangement& o) const { return wall == o.wall && desk == o.desk; }
    bool operator!=(const Arrangement& o) const { return !(*this == o); }
};

/// `swapped`: the operator turned the two round. It says nothing while there is one screen, and holds again when the projector is back.
Arrangement arrange(const std::vector<Screen>& screens, bool swapped);

/// A projector that is plugged in or out makes Windows report the screens several times within a second or two: what they say counts once it has stood still.
class Settling {
public:
    static constexpr std::int64_t kSettleMs = 2000;

    /// The screens may have changed: what they say now. Returns how long to wait before settled() is asked; none: nothing is different from what is in use.
    std::optional<std::int64_t> noted(const Arrangement& inUse, const Arrangement& seen, std::int64_t nowMs);
    /// The arrangement to go to, once `seen` has stood for kSettleMs; none: not yet, or nothing changed. Asked too early, or seen to be another one again, it
    /// starts to wait anew (waitMs()).
    std::optional<Arrangement> settled(const Arrangement& inUse, const Arrangement& seen, std::int64_t nowMs);
    /// How long until settled() can say something; -1: nothing is waited for.
    std::int64_t waitMs(std::int64_t nowMs) const;

private:
    std::optional<Arrangement> pending_;
    std::int64_t sinceMs_ = 0;
};

}  // namespace mithnah::shell::screens
