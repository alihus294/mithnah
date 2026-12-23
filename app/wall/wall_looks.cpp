#include "wall/wall_looks.h"

#include <algorithm>

namespace mithnah::wall {

namespace {
common::UtcMs plusMinutes(common::UtcMs at, int minutes) { return common::UtcMs{at.ms + minutes * common::kMsPerMinute}; }
}  // namespace

Look lookAt(common::UtcMs now, const std::optional<LookTimes>& times, theme::Occasion occasion) {
    if (occasion == theme::Occasion::Shahadah) return Look::Mourning;
    if (!times) return Look::Day;
    if (now < times->sunrise) return Look::Night;
    if (now < plusMinutes(times->maghrib, -kMaghribLookBeforeMinutes)) return Look::Day;
    if (now < plusMinutes(times->maghrib, kMaghribLookAfterMinutes)) return Look::Maghrib;
    return Look::Night;
}

std::optional<common::UtcMs> nextLookChange(common::UtcMs now, const std::optional<LookTimes>& times, theme::Occasion occasion) {
    if (!times || occasion == theme::Occasion::Shahadah) return std::nullopt;
    for (const common::UtcMs at : {times->sunrise, plusMinutes(times->maghrib, -kMaghribLookBeforeMinutes), plusMinutes(times->maghrib, kMaghribLookAfterMinutes)})
        if (now < at) return at;
    return std::nullopt;
}

WallPalette wallPalette(Look look) {
    switch (look) {
        case Look::Maghrib: return {QColor(0xff, 0xf0, 0xe2), QColor(0xec, 0xd0, 0xc8), QColor(0xff, 0xcf, 0x9f)};
        case Look::Night: return {QColor(0xee, 0xf3, 0xf7), QColor(0xb4, 0xc3, 0xd2), QColor(0xa9, 0xdc, 0xff)};
        case Look::Mourning: return {QColor(0xde, 0xdb, 0xd4), QColor(0xbc, 0xb9, 0xb2), QColor(0xff, 0xfa, 0xf0)};
        case Look::Day: break;
    }
    return {QColor(0xfb, 0xf4, 0xe4), QColor(0xcf, 0xdc, 0xcd), QColor(0xff, 0xdf, 0x9c)};
}

double channelY(const QSize& window) { return window.height() * kPlateChannelY / kPlateHeight; }

QRectF plateSource(const QSize& window) {
    if (window.isEmpty()) return QRectF(0, 0, kPlateWidth, kPlateHeight);
    const double scale = std::max(window.width() / double(kPlateWidth), window.height() / double(kPlateHeight));
    return QRectF(0, kPlateChannelY - channelY(window) / scale, window.width() / scale, window.height() / scale);
}

}  // namespace mithnah::wall
