// The old Electron app's prayer-config.json as the old app itself saw it: a line-faithful C++ port of
// src/main/prayer-times/config.js coerce(migrate(JSON.parse(text))) for schemaVersion 0 (missing), 1 and 2.
//
// This is stage 1 of the import. Its output is compared field by field with the old code run under node
// (tests/fixtures/legacy/oracle.js -> *.old-view.json), so stage 2 (config_mapping.h) starts from exactly what the operator saw.
// Deliberate differences from the old load(): a file the old app would have backed up and reset (too large, unparseable, newer
// schema) is an error here (nothing imported, file untouched), and a top-level value that is not an object is an error too (the old
// coerce silently produced defaults from it).
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "common/result.h"

namespace mithnah::legacy_import {

/// The adjustment keys in the old order.
inline constexpr std::array<const char*, 6> kLegacyPrayers = {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"};
/// KNOWN_FEATURES of the old config.js (Object.keys(defaultFeatures())), in that order.
inline constexpr std::array<const char*, 10> kLegacyFeatures = {"maghribPivot", "announcementBanner", "ramadanCountdown",
                                                                "qiblaDisplay", "autoContentToday", "autoLaunch", "kioskLock",
                                                                "settingsPin", "configBackup", "largeText"};

/// coerce() output. Numbers stay doubles because the old app kept any finite value (adjustments and calendarDayOffset are unbounded
/// there, e.g. 1e300 survives Math.round). Strings are QString because the old slice() counted UTF-16 code units.
struct LegacyView {
    /// Number(schemaVersion) || 0 of the file (before migrate stamped it).
    double sourceSchemaVersion = 0;
    double lat = 32.0256;
    double lng = 44.3269;
    QString locationName = QStringLiteral("Najaf");
    QString method = QStringLiteral("Jafari");
    QString madhab = QStringLiteral("Shafi");
    QString fiqh = QStringLiteral("shia");
    std::optional<QString> marja;
    bool onboardingCompleted = false;
    std::optional<double> locationAccuracyMeters;
    std::optional<QString> locationSource;
    std::optional<QString> locationFixedAt;
    QString calendar = QStringLiteral("jafari");
    double calendarDayOffset = 0;
    double maghribDelayMinutes = 0;
    QString mosqueName;
    bool hideAsr = false;
    bool hideIsha = false;
    QString occasionOverride = QStringLiteral("auto");
    QString clockFormat = QStringLiteral("24");
    std::array<double, 6> adjustments{};  // kLegacyPrayers order
    QString announcementText;
    double announcementAutoHideSeconds = 0;
    QString supportContact;
    QString imamName;
    QStringList imamList;
    /// The old coerce() kept a hash only when it matched salt$scrypt-hex. Only its presence is kept here: the new app cannot use it
    /// (DIRECTOR-VERDICT: PBKDF2 replaces scrypt) and the hash must never reach config, logs, notices or the UI.
    bool settingsPinHashPresent = false;
    std::array<bool, 10> features{};  // kLegacyFeatures order

    bool feature(const char* key) const;
};

/// Stage 1: parse and coerce. Errors: kErrTooLarge, kErrCorrupt, kErrFutureSchema (legacy_import/errors.h). Total for any bytes.
common::Result<LegacyView> parseLegacyConfig(const QByteArray& bytes);

/// The view in the old app's JSON shape (what JSON.stringify(coerce(...)) printed), for the oracle comparison, except that
/// settingsPinHash is replaced by the boolean "settingsPinHashPresent" (the oracle does the same): no hash ever leaves stage 1.
QJsonObject legacyViewToJson(const LegacyView& view);

}  // namespace mithnah::legacy_import
