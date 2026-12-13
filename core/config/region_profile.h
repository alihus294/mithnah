// The region this build was made for (phase 7 rulings 180-186): the profile content/profiles/<MITHNAH_REGION_PROFILE>.json, compiled
// in by tools/content/gen_region_profile.py. Nothing is read at run time, so a first run cannot fail on a missing profile.
//
// It decides ONLY the fresh-install defaults (defaultConfig()). A legacy import and an existing config keep their own place, zone and
// method (ruling 173/185); events and marjas stay global. UI text that names the region (onboarding «هل المسجد في {الاسم}؟») takes
// buildRegion().placeNameAr and never a literal (ruling 184): the name differs from build to build.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace mithnah::config {

struct RegionProfile {
    QString id;           ///< profile id, e.g. "ahsa" (the file name)
    int cityId = 0;       ///< id in content/data/cities.json
    QString placeNameAr;  ///< Arabic display name of the place; also the default location name
    double lat = 0;
    double lng = 0;
    QString zone;      ///< IANA zone name
    QString method;    ///< one of the 15 concrete method ids (never "Auto")
    QString calendar;  ///< "jafari" | "umm-al-qura" | "islamic-civil"

    /// The places offered by name (rulings 187/189/191: onboarding's village tiles and the settings location row), in order. The first
    /// `placeOwnCount` are the region's own (within `radiusKm` of the region's point; they fit on the screen without scrolling); the
    /// rest are other places worth a shortcut. Empty when the profile lists none.
    struct Place {
        int cityId = 0;          ///< row of content/data/cities.json, 0 when the place is not one
        QString nameAr;          ///< the name shown
        double lat = 0;
        double lng = 0;
        QStringList altNames;    ///< other spellings a search should match (Arabic or Latin)
    };
    QVector<Place> places;
    int placeOwnCount = 0;
    double radiusKm = 0;  ///< the region's own places lie within this distance of (lat, lng); 0 when the profile lists no places
};

/// The profile compiled into this build.
const RegionProfile& buildRegion();

/// content/data/regions.json as compiled into this build (the same bytes the profile gate checks).
QByteArray builtInRegionsJson();

}  // namespace mithnah::config
