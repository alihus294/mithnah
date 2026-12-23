// The wall's four looks (ruling 887): which one an instant has, its three text colours, and where its plate lies in a window. Pure: no clock,
// no widgets, no files. The two numbers below are the whole proposal for the hours; the owner has not ruled on them in words.
#pragma once

#include <QColor>
#include <QRectF>
#include <QSize>

#include <optional>

#include "common/civil_date.h"
#include "theme/tokens.h"

namespace mithnah::wall {

enum class Look { Day, Maghrib, Night, Mourning };

inline constexpr int kMaghribLookBeforeMinutes = 60;   ///< the maghrib look starts this long before maghrib
inline constexpr int kMaghribLookAfterMinutes = 45;    ///< and ends this long after it; then night until sunrise

/// The instants of the civil day the wall shows; nothing when there are no times to choose by.
struct LookTimes {
    common::UtcMs sunrise;
    common::UtcMs maghrib;
};

/// Mourning all day on a martyrdom (the effective occasion of today); else by the times; the day look without times.
Look lookAt(common::UtcMs now, const std::optional<LookTimes>& times, theme::Occasion occasion);
/// The next instant after `now` at which lookAt changes with the same arguments; nothing when none of today's is left.
std::optional<common::UtcMs> nextLookChange(common::UtcMs now, const std::optional<LookTimes>& times, theme::Occasion occasion);

/// The wall's text colours: `ink` what is read first, `soft` the supporting words, `highlight` the next prayer and the notices.
struct WallPalette {
    QColor ink, soft, highlight;
};
WallPalette wallPalette(Look look);

/// The plates are 1920x1080; the water channel in them is centred on y = 500.
inline constexpr int kPlateWidth = 1920;
inline constexpr int kPlateHeight = 1080;
inline constexpr double kPlateChannelY = 500;

/// The part of the plate a window shows, in plate pixels: it covers the window, keeps its own proportions (the star is never stretched) and
/// starts at the plate's left edge. A window wider than 16:9 loses rows above and below so that the channel keeps its share of the height.
QRectF plateSource(const QSize& window);
/// Where the middle of the channel is in the window: what divides the clock's zone from the prayers'.
double channelY(const QSize& window);

}  // namespace mithnah::wall
