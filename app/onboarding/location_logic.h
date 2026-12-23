// The pure part of choosing a location (no widgets): reading a typed coordinate, the zone of a point, and ONE config write.
//
// Rules (docs/rebuild/spec/spec-renderer-2.md, onboarding and location rows; defects 16, 25, 26):
//  - a chosen location is written in ONE ConfigStore::update(): lat, lng, name, zone, locationSource and locationFixedAt together, so a
//    refused change leaves the old location whole and the phone never sees half a location;
//  - the first-run finish adds the regional calculation method and onboardingCompleted in the SAME update (old finish() did the method
//    alignment, then a second setConfig); the settings picker never touches the method (old preset: alignMethodToRegion false);
//  - the name of a manual point is the operator's, or "موقع مخصص" (never the raw "lat, lng" string and never Latin "Custom": defects 25, 26);
//  - skipping writes only onboardingCompleted: the location stays the default and the settings screen keeps warning about it (defect 16).
#pragma once

#include <QString>

#include <optional>

#include "common/clock.h"
#include "common/result.h"
#include "config/config_store.h"
#include "prayer/regions.h"

namespace mithnah::onboarding {

/// A decimal number as a person types it: ASCII or Arabic-Indic or Persian digits, '.' or '٫' or ',' or '،' as the separator, '-' or '−' sign,
/// optional trailing degree sign, spaces and bidi marks ignored. Nothing else (no exponent, no letters). nullopt otherwise.
std::optional<double> parseDecimal(const QString& text);
std::optional<double> parseLatitude(const QString& text);   ///< -90..90
std::optional<double> parseLongitude(const QString& text);  ///< -180..180

struct LocationChoice {
    double lat = 0;
    double lng = 0;
    QString name;
    QString zone;     ///< IANA; empty keeps the config's zone
    QString source;   ///< "city" (offline list) or "manual"
};

/// "2026-12-12T09:30:00Z": locationFixedAt (printable ASCII, at most 40 characters).
QString isoUtc(const common::Clock& clock);

/// Writes the choice. `firstRun` adds the regional method (when `regions` is given) and onboardingCompleted = true.
common::Status applyLocation(config::ConfigStore& store, const common::Clock& clock, const LocationChoice& choice, bool firstRun,
                             const prayer::RegionTable* regions);

/// onboardingCompleted = true and nothing else.
common::Status skipOnboarding(config::ConfigStore& store);

/// Makes the place of `c` the one the build was made for: point, name and zone of the profile, no GPS accuracy; and its method when the point was
/// another one (the method of another region goes with that region). On a fresh install every value is already equal.
void applyRegionDefault(config::Config& c);

/// "Yes, the mosque is in the region the build was made for" (ruling 174): that place, whatever was stored (an import from the old app or an
/// unfinished run may hold another one, and the question named this one), becomes a CHOSEN place: locationSource "city", locationFixedAt now,
/// onboardingCompleted true, in ONE update. The default-location warning is gone because the place now has a source.
common::Status confirmDefaultLocation(config::ConfigStore& store, const common::Clock& clock);

}  // namespace mithnah::onboarding
