// Config schema v3 (work order 3A): the one config the wall, the settings screen and the phone share (`config.json` in the data
// folder, DIRECTOR-VERDICT "Persistence"). Field rules come from docs/rebuild/spec/spec-domain.md "Config rules" and the settings
// list of spec-renderer-2.md, with the Phase 3 changes:
//   - bounded numbers (lat -90..90, lng -180..180, (0,0) rejected, adjustments -60..60, maghrib delay 0..60, ...);
//   - new: `zone` (IANA name), `textSize` (replaces features.largeText and the old zoom keys), `hijriCorrection` (the operator's
//     correction of ONE Hijri month, hijri::MonthCorrection; it replaces the old global `calendarDayOffset`, which is dropped);
//   - phase 7: `update.auto`, optional (a file without it means true and is not an issue, so schema 3 stays 3);
//   - never in this file: the PIN hash and device tokens (secrets.json, work order 3B); `features.settingsPin` (whether a PIN is set
//     is asked of the secrets store, so the flag can never disagree with it).
//
// Two ways in, one rule set:
//   parseConfig(json)   LENIENT, for files: total over any JSON object; a field that breaks its rule gets its default and is named in
//                       `issues`; unknown keys are dropped. The result always passes validateConfig().
//   validateConfig(c)   STRICT, for mutations (after normalizeConfig): every violated rule is reported; the store refuses the change.
// configToJson/serializeConfig write every field; parseConfig(configToJson(c)) == c for every valid c.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <limits>
#include <optional>

#include "config/region_profile.h"
#include "storage/atomic_file.h"

namespace mithnah::config {

constexpr int kSchemaVersion = 3;
/// A config file larger than this is judged corrupt (the old app's limit; a valid v3 file is a few KB).
constexpr int kMaxFileBytes = 1024 * 1024;

// Bounds (string lengths are UTF-16 code units, as the old app's String.slice).
constexpr int kMaxMosqueName = 120;
constexpr int kMaxImamName = 120;
constexpr int kMaxLocationName = 120;
constexpr int kMaxAnnouncement = 240;
constexpr int kMaxSupportContact = 200;
constexpr int kMaxImamList = 40;
constexpr int kMaxImamListUtf8Bytes = 16 * 1024;
constexpr int kMaxMarjaId = 64;
constexpr int kMaxLocationFixedAt = 40;
constexpr int kMinAdjustment = -60;
constexpr int kMaxAdjustment = 60;
constexpr int kMaxMaghribDelay = 60;
constexpr int kMaxAnnouncementHideSeconds = 3600;
constexpr int kMaxLocationAccuracyMeters = 1000000;

// Error codes of this module (stable "area.reason" strings; 3D's catalogue covers them).
/// A mutation broke a field rule (the message names the fields).
inline constexpr const char kErrInvalidValue[] = "config.invalid_value";
/// The config file was written by a newer app version: readable, never overwritten.
inline constexpr const char kErrReadOnly[] = "config.read_only";
/// The config file could not be read (transient lock that outlasted the retries, or an I/O error): nothing may be saved, or the
/// newer data on disk would be lost. load() again later.
inline constexpr const char kErrUnavailable[] = "config.unavailable";
/// load() has not run yet.
inline constexpr const char kErrNotLoaded[] = "config.not_loaded";
/// A mutation was called from a thread other than the store's (main) thread.
inline constexpr const char kErrWrongThread[] = "config.wrong_thread";
/// undo() with an empty undo stack.
inline constexpr const char kErrNothingToUndo[] = "config.nothing_to_undo";
/// The save failed (the message carries the storage code); memory, undo stack and listeners are unchanged. A locked file is not
/// this: it is reported as storage::kErrTransient.
inline constexpr const char kErrSaveFailed[] = "config.save_failed";
/// A migration step failed or no step exists for the file's version.
inline constexpr const char kErrMigration[] = "config.migration_failed";

/// Prayer keys of `adjustmentsMinutes`, in display order.
constexpr std::array<const char*, 6> kPrayerKeys = {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"};

struct Location {
    // NaN until defaultConfigFor() sets the region's point: a Location nobody filled fails validation instead of passing for a place.
    double lat = std::numeric_limits<double>::quiet_NaN();
    double lng = std::numeric_limits<double>::quiet_NaN();
    QString name;
};

/// hijri::MonthCorrection as stored: Hijri year 1356..1500, month 1..12, deltaDays -1 or +1 (0 is stored as "no correction").
struct HijriCorrection {
    int year = 0;
    int month = 0;
    int deltaDays = 0;
};

struct Features {
    bool maghribPivot = true;
    bool ramadanCountdown = true;
    bool configBackup = true;
    bool announcementBanner = false;
    bool qiblaDisplay = false;
    bool autoContentToday = false;
    bool autoLaunch = false;
    bool kioskLock = false;  // security field: never undone
};

struct Config {
    Location location;
    QString zone;                       // IANA name, time::isSafeZoneName
    QString method;                     // prayer::isValidMethodId ("Auto" or one of the 15)
    QString madhab;                     // "Shafi" | "Hanafi"
    QString fiqh;                       // "shia" | "sunni"
    std::optional<QString> marja;       // [A-Za-z0-9_-]{1,64} or none
    bool onboardingCompleted = false;   // never undone
    std::optional<int> locationAccuracyMeters;
    std::optional<QString> locationSource;   // one of kLocationSources
    std::optional<QString> locationFixedAt;  // printable ASCII, <= 40
    QString calendar;                   // "jafari" | "umm-al-qura" | "islamic-civil"
    std::optional<HijriCorrection> hijriCorrection;
    int maghribDelayMinutes = 0;
    QString mosqueName;
    bool hideAsr = false;
    bool hideIsha = false;
    QString occasionOverride;           // "auto" | "normal" | "shahadah" | "wiladah" | "eid"
    QString clockFormat;                // "12" | "24"
    std::array<int, 6> adjustmentsMinutes{};  // kPrayerKeys order
    QString announcementText;
    int announcementAutoHideSeconds = 0;
    QString supportContact;
    QString imamName;
    QStringList imamList;
    QString textSize;                   // "normal" | "large" | "x-large"
    bool updateAuto = true;             // "update.auto": look for updates over the network by itself (phase 7, optional in files)
    Features features;
};

bool operator==(const Config& a, const Config& b);
inline bool operator!=(const Config& a, const Config& b) { return !(a == b); }

/// Allowed values of the enumerated string fields.
const QStringList& locationSources();
const QStringList& textSizes();

/// The fresh-install config: defaultConfigFor(buildRegion()).
Config defaultConfig();
/// The fresh-install config for `region`: its place (name = placeNameAr), zone, method and calendar; madhab Shafi, fiqh shia, text
/// size large, clock 12 h. Only a true first run gets it; a legacy import and an existing config keep their own values (ruling 173).
Config defaultConfigFor(const RegionProfile& region);

struct ParseOutcome {
    Config config;
    /// Dotted keys of the fields that broke a rule and got their default ("location", "adjustmentsMinutes.fajr", "imamList" ...).
    QStringList issues;
};

/// LENIENT: any JSON object -> a valid config (see the file comment). `schemaVersion` is ignored here (the store checks it).
/// Exception to "gets its default" (ruling 188): a broken `method` beside a valid point of the file's own takes the method region
/// detection gives for that point (content/data/regions.json, built in); with no valid point it takes the build region's.
ParseOutcome parseConfig(const QJsonObject& json);

/// Trims strings, drops empty/duplicate imam names (case-insensitive, first kept), maps an empty mosque name to the default and a
/// hijriCorrection with deltaDays 0 to none. Applied to every mutation before validateConfig().
void normalizeConfig(Config& config);

/// STRICT: dotted keys of every violated rule (empty = valid).
QStringList validateConfig(const Config& config);

/// Every field, with "schemaVersion": kSchemaVersion.
QJsonObject configToJson(const Config& config);
/// The file bytes (indented JSON, keys sorted).
QByteArray serializeConfig(const Config& config);

/// `schemaVersion` of a config object: a JSON number that is a whole number >= 1, else nullopt.
std::optional<double> schemaVersionOf(const QJsonObject& json);

/// The storage validator's judgement of a config file. Corrupt: not a JSON object, larger than kMaxFileBytes, schemaVersion
/// missing / not a whole number / below `minReadableVersion`. KeepUntouched: schemaVersion above kSchemaVersion (a newer app wrote
/// it). Intact: otherwise (field-level problems are repaired by parseConfig, not judged here).
storage::Verdict judgeConfigBytes(const QByteArray& bytes, int minReadableVersion);

}  // namespace mithnah::config
