// The region this build was made for (phase 7 rulings 180-186): the profile content/profiles/<MITHNAH_REGION_PROFILE>.json, compiled
// in by tools/content/gen_region_profile.py. Nothing is read at run time, so a first run cannot fail on a missing profile.
//
// It decides ONLY the fresh-install defaults (defaultConfig()). A legacy import and an existing config keep their own place, zone and
// method (ruling 173/185); events and marjas stay global. UI text that names the region (onboarding «هل المسجد في {الاسم}؟») takes
// buildRegion().placeNameAr and never a literal (ruling 184): the name differs from build to build.
#pragma once

#include <QString>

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
};

/// The profile compiled into this build.
const RegionProfile& buildRegion();

}  // namespace mithnah::config
