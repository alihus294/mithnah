// Stage 2 of the legacy import: the old app's view of prayer-config.json (legacy_config.h) -> the new config's fields, plus one
// notice for every value that did not come over unchanged (DIRECTOR-VERDICT section 6; PHASE3-ORDERS 3C).
//
// MappedConfig is a plain struct on purpose: work order 3A (core/config, schema v3) runs in parallel; its adapter turns this struct
// into a ConfigStore document. Field names follow the old file where the meaning did not change.
//
// Mapping (old view -> new):
//   location            kept when finite, lat in [-90, 90], lng in [-180, 180] and not exactly (0, 0); otherwise the old default
//                       (Najaf 32.0256, 44.3269), onboardingCompleted = false, notice location_invalid
//   location.name       kept when it is wall text (after cleaning, notice text_cleaned) of at most 120 units; otherwise the
//                       nearest city's display name, notice location_name_replaced (the old app had no length limit here)
//   zone (new)          IANA zone of the nearest city in content/data/cities.json, notice zone_from_nearest_city (informational)
//   method, madhab, fiqh, onboardingCompleted, hideAsr, hideIsha, occasionOverride, clockFormat, maghribDelayMinutes (0..60),
//   announcementAutoHideSeconds (0..3600)                       unchanged (the old coerce already enforced the same sets/bounds)
//   marja               kept when it is a shipped marja id; "" or null -> null; another id -> null, notice marja_unknown
//   calendar            jafari, umm-al-qura, islamic-civil unchanged; intl-islamic -> jafari (calendar_remapped);
//                       islamic-tbla -> islamic-civil (calendar_day_shift: the shown day is one less)
//   calendarDayOffset   dropped; notice hijri_offset_dropped when it was not 0. No current-month correction is created.
//   adjustmentsMinutes  kept within [-60, 60]; a value outside is reset to 0 (the computed time), notice adjustment_reset
//   mosqueName, announcementText, supportContact, imamName, imamList entries
//                       wall text (common/wall_text.h): tabs/line breaks -> space, other refused code points removed, notice
//                       text_cleaned; nothing visible left -> default ("مئذنة" for mosqueName, "" otherwise; an imam list entry is
//                       removed), notice text_dropped. The imam list is de-duplicated again after cleaning.
//   settingsPinHash     dropped; notice pin_dropped when the old app had a PIN (hash present or features.settingsPin on)
//   features.settingsPin dropped (whether a PIN is set lives in the secrets file, work order 3B)
//   features.kioskLock  forced off (no PIN comes over, a lock without a PIN cannot be opened); notice kiosk_lock_off when it was on
//   features.largeText  -> textSize "large" / "normal"
//   other features      unchanged
//   locationAccuracyMeters (0..1,000,000), locationSource (gps, phone-gps, manual, timezone, city, phone, import),
//   locationFixedAt (printable ASCII, <= 40)   kept when inside those rules (work order 3A's schema); otherwise dropped, notice
//                       gps_provenance_dropped naming the field
// Notices carry codes, field names and numbers only: never user text, never anything from the PIN hash.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <vector>

#include "legacy_import/city_index.h"
#include "legacy_import/legacy_config.h"

namespace mithnah::legacy_import {

/// New feature flags, in this order (settingsPin and largeText are gone, see the mapping above).
inline constexpr std::array<const char*, 8> kMappedFeatures = {"maghribPivot", "announcementBanner", "ramadanCountdown",
                                                               "qiblaDisplay", "autoContentToday", "autoLaunch", "kioskLock",
                                                               "configBackup"};

struct MappedConfig {
    double lat = 0;
    double lng = 0;
    QString locationName;
    QString zone;
    QString method;
    QString madhab;
    QString fiqh;
    std::optional<QString> marja;
    bool onboardingCompleted = false;
    std::optional<int> locationAccuracyMeters;
    std::optional<QString> locationSource;
    std::optional<QString> locationFixedAt;
    QString calendar;  ///< "jafari", "umm-al-qura" or "islamic-civil"
    int maghribDelayMinutes = 0;
    QString mosqueName;
    bool hideAsr = false;
    bool hideIsha = false;
    QString occasionOverride;
    QString clockFormat;
    std::array<int, 6> adjustments{};  ///< kLegacyPrayers order, each in [-60, 60]
    QString announcementText;
    int announcementAutoHideSeconds = 0;
    QString supportContact;
    QString imamName;
    QStringList imamList;
    QString textSize;  ///< "large" or "normal"
    std::array<bool, 8> features{};  ///< kMappedFeatures order
};

struct Notice {
    QString code;    ///< one of the kNotice* codes in errors.h
    QString field;   ///< the old field, e.g. "adjustmentsMinutes.fajr"
    QString detail;  ///< numbers/ids only, e.g. "old=500"; never user text, never secret
};

struct ImportedConfig {
    MappedConfig config;
    std::vector<Notice> notices;
};

struct MappingContext {
    const CityIndex& cities;
    /// Ids of content/data/marjas.json.
    QStringList marjaIds;
};

/// Stage 2. Total: every view maps.
ImportedConfig mapLegacyConfig(const LegacyView& view, const MappingContext& ctx);

/// Stage 1 + 2 on the bytes of prayer-config.json. Errors are stage 1's.
common::Result<ImportedConfig> importLegacyConfig(const QByteArray& bytes, const MappingContext& ctx);

/// The mapped config as JSON (golden fixtures, and the input of 3A's adapter until it consumes the struct directly).
QJsonObject mappedConfigToJson(const MappedConfig& config);
/// Notices as [{code, field, detail}].
QJsonArray noticesToJson(const std::vector<Notice>& notices);

}  // namespace mithnah::legacy_import
