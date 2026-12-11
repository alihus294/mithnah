#include "legacy_import/config_mapping.h"

#include <QLocale>
#include <QSet>

#include <cmath>
#include <cstring>

#include "common/wall_text.h"
#include "hijri/calendar_id.h"
#include "legacy_import/detail/js_value.h"
#include "legacy_import/errors.h"

namespace mithnah::legacy_import {

namespace {

constexpr double kDefaultLat = 32.0256;  // the old defaultConfig() location (Najaf)
constexpr double kDefaultLng = 44.3269;
const QString kDefaultMosqueName = QStringLiteral("مئذنة");
constexpr int kMaxLocationName = 120;
constexpr double kMaxAccuracyMeters = 1000000;
constexpr int kMaxFixedAt = 40;

const QStringList& locationSources() {
    // Old app: gps, phone-gps, manual, timezone. New app (work order 3A): city, phone, import.
    static const QStringList v = {QStringLiteral("gps"),      QStringLiteral("phone-gps"), QStringLiteral("manual"),
                                  QStringLiteral("timezone"), QStringLiteral("city"),      QStringLiteral("phone"),
                                  QStringLiteral("import")};
    return v;
}

bool isPrintableAscii(const QString& s, int max) {
    if (s.size() > max) return false;
    for (QChar ch : s) {
        if (ch.unicode() < 0x20 || ch.unicode() > 0x7E) return false;
    }
    return true;
}

enum class TextOutcome { Unchanged, Cleaned, Dropped };

// Makes `text` wall text with the least loss: tab/line break/form feed -> space, every other refused code point (and lone surrogate)
// removed, then the ends trimmed. Dropped when nothing visible remains (an empty input stays Unchanged).
TextOutcome cleanWallText(const QString& text, QString* out) {
    if (text.isEmpty() || common::isWallText(text)) {
        *out = text;
        return TextOutcome::Unchanged;
    }
    QString cleaned;
    cleaned.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        char32_t cp = c.unicode();
        int units = 1;
        if (c.isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) {
            cp = QChar::surrogateToUcs4(c, text[i + 1]);
            units = 2;
        } else if (c.isSurrogate()) {
            continue;  // lone surrogate (e.g. left by the old slice(0, n) cutting a pair)
        }
        if (cp == 0x09 || cp == 0x0A || cp == 0x0B || cp == 0x0C || cp == 0x0D || cp == 0x85 || cp == 0x2028 || cp == 0x2029) {
            cleaned.append(QLatin1Char(' '));
        } else if (common::isWallTextAllowed(cp)) {
            cleaned.append(text.mid(i, units));
        }
        i += units - 1;
    }
    cleaned = detail::jsTrim(cleaned);
    if (!common::isWallText(cleaned)) {
        out->clear();
        return TextOutcome::Dropped;
    }
    *out = cleaned;
    return TextOutcome::Cleaned;
}

void notice(std::vector<Notice>& n, const char* code, const QString& field, const QString& detail = QString()) {
    n.push_back(Notice{QLatin1String(code), field, detail});
}

// A free-text field with a default for "nothing displayable".
QString mapText(const QString& value, const QString& fallback, const QString& field, std::vector<Notice>& notices) {
    QString out;
    switch (cleanWallText(value, &out)) {
    case TextOutcome::Unchanged:
        return out;
    case TextOutcome::Cleaned:
        notice(notices, kNoticeTextCleaned, field);
        return out;
    case TextOutcome::Dropped:
        notice(notices, kNoticeTextDropped, field);
        return fallback;
    }
    return fallback;
}

QString numberText(double v) { return QString::number(v, 'g', QLocale::FloatingPointShortest); }

}  // namespace

ImportedConfig mapLegacyConfig(const LegacyView& v, const MappingContext& ctx) {
    ImportedConfig result;
    MappedConfig& c = result.config;
    std::vector<Notice>& n = result.notices;

    // --- location and zone ---
    const bool locationValid = std::isfinite(v.lat) && std::isfinite(v.lng) && v.lat >= -90 && v.lat <= 90 && v.lng >= -180
                               && v.lng <= 180 && !(v.lat == 0 && v.lng == 0);
    c.onboardingCompleted = v.onboardingCompleted;
    if (locationValid) {
        c.lat = v.lat;
        c.lng = v.lng;
    } else {
        c.lat = kDefaultLat;
        c.lng = kDefaultLng;
        c.onboardingCompleted = false;
        notice(n, kNoticeLocationInvalid, QStringLiteral("location"),
               QStringLiteral("lat=") + numberText(v.lat) + QStringLiteral(" lng=") + numberText(v.lng));
    }
    const std::optional<NearestCity> city = ctx.cities.nearest(c.lat, c.lng);
    if (city) {
        c.zone = city->zone;
        notice(n, kNoticeZoneFromCity, QStringLiteral("zone"),
               QStringLiteral("city=") + QString::number(city->id) + QStringLiteral(" zone=") + city->zone
                   + QStringLiteral(" distanceKm=") + QString::number(city->distanceKm, 'f', 1));
    }
    if (!locationValid) {
        c.locationName = QStringLiteral("Najaf");
    } else {
        QString name;
        const TextOutcome t = cleanWallText(v.locationName, &name);
        if (t == TextOutcome::Unchanged && !name.isEmpty() && name.size() <= kMaxLocationName) {
            c.locationName = name;
        } else if (t == TextOutcome::Cleaned && name.size() <= kMaxLocationName) {
            c.locationName = name;
            notice(n, kNoticeTextCleaned, QStringLiteral("location.name"));
        } else {
            c.locationName = city ? city->displayName() : QStringLiteral("Najaf");
            notice(n, kNoticeLocationNameReplaced, QStringLiteral("location.name"),
                   city ? QStringLiteral("city=") + QString::number(city->id) : QString());
        }
    }

    // --- calculation ---
    c.method = v.method;
    c.madhab = v.madhab;
    c.fiqh = v.fiqh;
    if (v.marja && !v.marja->isEmpty()) {
        if (ctx.marjaIds.contains(*v.marja)) {
            c.marja = *v.marja;
        } else {
            notice(n, kNoticeMarjaUnknown, QStringLiteral("marja"));
        }
    }
    c.maghribDelayMinutes = static_cast<int>(v.maghribDelayMinutes);  // already an integer in [0, 60]
    for (std::size_t i = 0; i < kLegacyPrayers.size(); ++i) {
        const double a = v.adjustments[i];  // an integer, unbounded in the old app
        if (a >= -60 && a <= 60) {
            c.adjustments[i] = static_cast<int>(a);
        } else {
            c.adjustments[i] = 0;
            notice(n, kNoticeAdjustmentReset, QStringLiteral("adjustmentsMinutes.") + QLatin1String(kLegacyPrayers[i]),
                   QStringLiteral("old=") + numberText(a));
        }
    }

    // --- Hijri ---
    const std::optional<hijri::ParsedCalendarId> cal = hijri::parseCalendarId(v.calendar.toStdString());
    const hijri::CalendarId calId = cal ? cal->id : hijri::CalendarId::Jafari;  // the old view only holds the 5 old ids
    c.calendar = QLatin1String(hijri::calendarIdToString(calId));
    if (cal && cal->legacy) {
        const bool dayShift = calId == hijri::CalendarId::IslamicCivil;
        notice(n, dayShift ? kNoticeCalendarDayShift : kNoticeCalendarRemapped, QStringLiteral("calendar"),
               v.calendar + QStringLiteral("->") + c.calendar);
    }
    if (v.calendarDayOffset != 0) {
        notice(n, kNoticeHijriOffsetDropped, QStringLiteral("calendarDayOffset"),
               QStringLiteral("old=") + numberText(v.calendarDayOffset));
    }

    // --- display ---
    c.mosqueName = mapText(v.mosqueName, kDefaultMosqueName, QStringLiteral("mosqueName"), n);
    c.hideAsr = v.hideAsr;
    c.hideIsha = v.hideIsha;
    c.occasionOverride = v.occasionOverride;
    c.clockFormat = v.clockFormat;
    c.announcementText = mapText(v.announcementText, QString(), QStringLiteral("announcementText"), n);
    c.announcementAutoHideSeconds = static_cast<int>(v.announcementAutoHideSeconds);  // already an integer in [0, 3600]
    c.supportContact = mapText(v.supportContact, QString(), QStringLiteral("supportContact"), n);
    c.imamName = mapText(v.imamName, QString(), QStringLiteral("imamName"), n);
    QSet<QString> seen;
    for (int i = 0; i < v.imamList.size(); ++i) {
        const QString field = QStringLiteral("imamList.") + QString::number(i);
        QString entry;
        const TextOutcome t = cleanWallText(v.imamList[i], &entry);
        if (t == TextOutcome::Dropped) {
            notice(n, kNoticeTextDropped, field);
            continue;
        }
        if (t == TextOutcome::Cleaned) notice(n, kNoticeTextCleaned, field);
        const QString key = entry.toLower();
        if (seen.contains(key)) continue;  // a duplicate only after cleaning: the same name is still listed
        seen.insert(key);
        c.imamList.append(entry);
    }
    c.textSize = v.feature("largeText") ? QStringLiteral("large") : QStringLiteral("normal");

    // --- features and security ---
    for (std::size_t i = 0; i < kMappedFeatures.size(); ++i) c.features[i] = v.feature(kMappedFeatures[i]);
    if (v.feature("kioskLock")) {
        c.features[6] = false;
        notice(n, kNoticeKioskLockOff, QStringLiteral("features.kioskLock"));
    }
    if (v.settingsPinHashPresent || v.feature("settingsPin")) notice(n, kNoticePinDropped, QStringLiteral("settingsPinHash"));
    if (v.locationAccuracyMeters) {
        if (*v.locationAccuracyMeters <= kMaxAccuracyMeters) {
            c.locationAccuracyMeters = static_cast<int>(*v.locationAccuracyMeters);  // an integer >= 0 already
        } else {
            notice(n, kNoticeGpsProvenanceDropped, QStringLiteral("locationAccuracyMeters"),
                   QStringLiteral("old=") + numberText(*v.locationAccuracyMeters));
        }
    }
    if (v.locationSource) {
        if (locationSources().contains(*v.locationSource)) {
            c.locationSource = *v.locationSource;
        } else {
            notice(n, kNoticeGpsProvenanceDropped, QStringLiteral("locationSource"));
        }
    }
    if (v.locationFixedAt) {
        if (isPrintableAscii(*v.locationFixedAt, kMaxFixedAt)) {
            c.locationFixedAt = *v.locationFixedAt;
        } else {
            notice(n, kNoticeGpsProvenanceDropped, QStringLiteral("locationFixedAt"));
        }
    }
    return result;
}

common::Result<ImportedConfig> importLegacyConfig(const QByteArray& bytes, const MappingContext& ctx) {
    common::Result<LegacyView> view = parseLegacyConfig(bytes);
    if (!view) return view.error();
    return mapLegacyConfig(view.value(), ctx);
}

QJsonObject mappedConfigToJson(const MappedConfig& c) {
    QJsonObject o;
    o.insert(QStringLiteral("location"), QJsonObject{{QStringLiteral("lat"), c.lat},
                                                      {QStringLiteral("lng"), c.lng},
                                                      {QStringLiteral("name"), c.locationName}});
    o.insert(QStringLiteral("zone"), c.zone);
    o.insert(QStringLiteral("method"), c.method);
    o.insert(QStringLiteral("madhab"), c.madhab);
    o.insert(QStringLiteral("fiqh"), c.fiqh);
    o.insert(QStringLiteral("marja"), c.marja ? QJsonValue(*c.marja) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("onboardingCompleted"), c.onboardingCompleted);
    o.insert(QStringLiteral("locationAccuracyMeters"),
             c.locationAccuracyMeters ? QJsonValue(*c.locationAccuracyMeters) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("locationSource"), c.locationSource ? QJsonValue(*c.locationSource) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("locationFixedAt"), c.locationFixedAt ? QJsonValue(*c.locationFixedAt) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("calendar"), c.calendar);
    o.insert(QStringLiteral("maghribDelayMinutes"), c.maghribDelayMinutes);
    o.insert(QStringLiteral("mosqueName"), c.mosqueName);
    o.insert(QStringLiteral("hideAsr"), c.hideAsr);
    o.insert(QStringLiteral("hideIsha"), c.hideIsha);
    o.insert(QStringLiteral("occasionOverride"), c.occasionOverride);
    o.insert(QStringLiteral("clockFormat"), c.clockFormat);
    QJsonObject adj;
    for (std::size_t i = 0; i < kLegacyPrayers.size(); ++i) adj.insert(QLatin1String(kLegacyPrayers[i]), c.adjustments[i]);
    o.insert(QStringLiteral("adjustmentsMinutes"), adj);
    o.insert(QStringLiteral("announcementText"), c.announcementText);
    o.insert(QStringLiteral("announcementAutoHideSeconds"), c.announcementAutoHideSeconds);
    o.insert(QStringLiteral("supportContact"), c.supportContact);
    o.insert(QStringLiteral("imamName"), c.imamName);
    o.insert(QStringLiteral("imamList"), QJsonArray::fromStringList(c.imamList));
    o.insert(QStringLiteral("textSize"), c.textSize);
    QJsonObject f;
    for (std::size_t i = 0; i < kMappedFeatures.size(); ++i) f.insert(QLatin1String(kMappedFeatures[i]), c.features[i]);
    o.insert(QStringLiteral("features"), f);
    return o;
}

QJsonArray noticesToJson(const std::vector<Notice>& notices) {
    QJsonArray a;
    for (const Notice& x : notices) {
        a.append(QJsonObject{{QStringLiteral("code"), x.code}, {QStringLiteral("field"), x.field}, {QStringLiteral("detail"), x.detail}});
    }
    return a;
}

}  // namespace mithnah::legacy_import
