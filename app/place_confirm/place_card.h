// The place card of a confirmation (rulings 193, 200, 201): what a person reads before a point is kept. Built from a point and painted into a rectangle;
// the first-run / settings location screens and ConfirmOverlay (a place a phone proposed) show the same card the same way.
//
//   heading (the place's name)   [coordinates and «قرب: {الاسم}، {المسافة} كم»: only for a typed / pasted / proposed point; a named place shows
//   its name only (rulings 176, 204: no country, no coordinates, no zone line)]
//   today's five times (الفجر الظهر العصر المغرب العشاء) computed with the prayer service for that point; hidden where there are none (polar)
#pragma once

#include <QRect>
#include <QString>
#include <QVector>

#include <optional>

#include "common/clock.h"
#include "config/schema.h"
#include "geo/nearest_place.h"
#include "legacy_import/city_index.h"
#include "prayer/regions.h"
#include "settings/kit.h"
#include "time/time_source.h"

class QPainter;

namespace mithnah::place_confirm {

struct TimeCell {
    QString name;
    QString time;
};

struct Card {
    QString name;         ///< the heading
    QString coordinates;  ///< «العرض ٢٥٫٣٦٤٧، الطول ٤٩٫٥٨٧٦»; only on the card of a typed, pasted or proposed point (empty hides the line)
    QString nearLine;     ///< «قرب: …، ١٫٨ كم»; empty hides the line
    QVector<TimeCell> times;
    bool clockUnset = false;   ///< the clock is not set: a sentence says so where the times would be (COH-W2, ruling 624)
    std::optional<geo::NearPlace> near;   ///< what nearLine says (tests, callers that log it)
};

struct PointInput {
    QString name;            ///< the heading: a city's or village's name, or «موقع مخصص»
    double lat = 0;
    double lng = 0;
    QString zone;            ///< IANA; empty takes the config's zone
    bool showNear = false;   ///< a point typed, pasted or proposed by a phone: its card has the coordinates and the «قرب» line
    bool regionalMethod = false;  ///< the method the region detection gives for the point (a first run outside the build's own region); else the config's
};

struct Sources {
    const legacy_import::CityIndex* cities = nullptr;   ///< for the «قرب» line (the profile's own places are always considered)
    const prayer::RegionTable* regions = nullptr;
    QString tzDir;                                      ///< shell::place::defaultTzDir() when empty
};

/// "١٫٨" below 10 km, "٣٢" above: Arabic-Indic digits.
QString kmText(double km);
/// «قرب: {الاسم}، ١٫٨ كم»; a city with no Arabic name keeps its Latin letters in order.
QString nearLineText(const geo::NearPlace& near);

/// Builds the card. `config` supplies the madhab, adjustments, maghrib delay, clock format and (when the point names no zone) the zone.
/// `now` is the wall's time (FeatureHost::clock) and `trust` how far it can be trusted (FeatureHost::timeTrust()): the card never shows times the wall
/// itself would not show.
Card buildCard(const PointInput& point, const Sources& sources, const config::Config& config, common::UtcMs now, time::TimeTrust trust);

/// Design sizes of the times (ruling 203: at least 28 px on a 720p screen; the names are in the normal text colour, not dim).
inline constexpr double kTimeValueDesignPx = 40;
inline constexpr double kTimeNameDesignPx = 40;

/// Paints the card into `rect` (a card background, then the lines). The same pixels wherever it is used. Returns the y below the last line
/// (the region question writes its sentence there).
int paintCard(QPainter* p, const settings::kit::Look& look, const QRect& rect, const Card& card);

}  // namespace mithnah::place_confirm
