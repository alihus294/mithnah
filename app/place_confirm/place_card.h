// The place card of a confirmation (rulings 193, 200, 201): what a person reads before a point is kept. Built from a point and painted into a rectangle;
// the first-run / settings location screens and ConfirmOverlay (a place a phone proposed) show the same card the same way.
//
//   heading (the place's name)   country (hidden when empty)   coordinates   zone («غرينتش +٣», hidden when unreadable)
//   «قرب: {الاسم}، {المسافة} كم»  (only for a typed / pasted / proposed point: a named place needs no name near it)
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

class QPainter;

namespace mithnah::place_confirm {

struct TimeCell {
    QString name;
    QString time;
};

struct Card {
    QString name;         ///< the heading
    QString country;      ///< Arabic; empty hides the line
    QString coordinates;  ///< «العرض ٢٥٫٣٦٤٧، الطول ٤٩٫٥٨٧٦»
    QString zone;         ///< «غرينتش +٣»; empty hides the line
    QString nearLine;     ///< «قرب: …، ١٫٨ كم»; empty hides the line
    QVector<TimeCell> times;
    std::optional<geo::NearPlace> near;   ///< what nearLine says (tests, callers that log it)
};

struct PointInput {
    QString name;            ///< the heading: a city's or village's name, or «موقع مخصص»
    double lat = 0;
    double lng = 0;
    QString zone;            ///< IANA; empty takes the config's zone
    QString countryIso;      ///< alpha-2; empty or unknown: no country line
    bool showNear = false;   ///< a point typed, pasted or proposed by a phone
    bool regionalMethod = false;  ///< the method the region detection gives for the point (a first run outside the build's own region); else the config's
};

struct Sources {
    const legacy_import::CityIndex* cities = nullptr;   ///< for the «قرب» line (the profile's own places are always considered)
    const prayer::RegionTable* regions = nullptr;
    QString tzDir;                                      ///< shell::place::defaultTzDir() when empty
};

/// "١٫٨" below 10 km, "٣٢" above: Arabic-Indic digits.
QString kmText(double km);
/// «قرب: النجف الأشرف، ١٫٨ كم»; a city with no Arabic name keeps its Latin letters in order.
QString nearLineText(const geo::NearPlace& near);

/// Builds the card. `config` supplies the madhab, adjustments, maghrib delay, clock format and (when the point names no zone) the zone.
Card buildCard(const PointInput& point, const Sources& sources, const config::Config& config, common::UtcMs now);

/// Paints the card into `rect` (a card background, then the lines). The same pixels wherever it is used.
void paintCard(QPainter* p, const settings::kit::Look& look, const QRect& rect, const Card& card);

}  // namespace mithnah::place_confirm
