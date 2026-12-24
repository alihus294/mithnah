#include "config/schema.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSet>

#include <cmath>
#include <optional>

#include "common/wall_text.h"
#include "hijri/calendar_id.h"
#include "hijri/hijri_calendar.h"
#include "prayer/methods.h"
#include "prayer/regions.h"
#include "time/zone.h"

namespace mithnah::config {

namespace {

const QString kDefaultMosqueName = QStringLiteral("مئذنة");  // old defaults.js

QString key(const char* k) { return QString::fromLatin1(k); }

/// regions.json's method for the point (defaultMethodFor: the region's, else the fallback), from the table built into this build;
/// `otherwise` only if that table does not parse (the profile gate makes sure it does).
QString detectedMethod(double lat, double lng, const QString& otherwise) {
    static const std::optional<prayer::RegionTable> table = []() -> std::optional<prayer::RegionTable> {
        auto t = prayer::RegionTable::fromJson(builtInRegionsJson());
        if (!t) return std::nullopt;
        return t.value();
    }();
    return table ? QString::fromStdString(table->defaultMethodFor(lat, lng)) : otherwise;
}

/// A JSON number that is a whole number inside [lo, hi]; checked BEFORE any cast (a double out of int range is UB to convert).
std::optional<int> intIn(const QJsonValue& v, int lo, int hi) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!std::isfinite(d) || d != std::floor(d) || d < lo || d > hi) return std::nullopt;
    return static_cast<int>(d);
}

std::optional<double> finiteIn(const QJsonValue& v, double lo, double hi) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!std::isfinite(d) || d < lo || d > hi) return std::nullopt;
    return d;
}

/// Cuts to `max` UTF-16 units without leaving half a surrogate pair.
QString truncated(QString s, int max) {
    if (s.size() <= max) return s;
    s.truncate(max);
    if (!s.isEmpty() && s.at(s.size() - 1).isHighSurrogate()) s.chop(1);
    return s;
}

/// File text: trimmed, cut to `max`, trimmed again; nullopt when the result is not a WallText (or empty when !allowEmpty).
std::optional<QString> fileText(const QJsonValue& v, int max, bool allowEmpty) {
    if (!v.isString()) return std::nullopt;
    const QString s = truncated(v.toString().trimmed(), max).trimmed();
    if (s.isEmpty()) return allowEmpty ? std::optional<QString>(s) : std::nullopt;
    if (!common::isWallText(s)) return std::nullopt;
    return s;
}

bool isMarjaId(const QString& s) {
    if (s.isEmpty() || s.size() > kMaxMarjaId) return false;
    for (const QChar c : s) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' || u == '-';
        if (!ok) return false;
    }
    return true;
}

bool isPrintableAscii(const QString& s, int max) {
    if (s.isEmpty() || s.size() > max) return false;
    for (const QChar c : s) {
        if (c.unicode() < 0x20 || c.unicode() > 0x7E) return false;
    }
    return true;
}

bool validLatLng(double lat, double lng) {
    if (!std::isfinite(lat) || !std::isfinite(lng)) return false;
    if (lat < -90.0 || lat > 90.0 || lng < -180.0 || lng > 180.0) return false;
    return !(lat == 0.0 && lng == 0.0);  // the Number(null) = 0 defect (spec-domain defect 4): (0,0) is never a mosque
}

bool validCorrection(const HijriCorrection& c) {
    return c.year >= hijri::kFirstSupportedYear && c.year <= hijri::kLastSupportedYear && c.month >= 1 && c.month <= 12 &&
           (c.deltaDays == -1 || c.deltaDays == 1);
}

int utf8Bytes(const QStringList& list) {
    int n = 0;
    for (const QString& s : list) n += s.toUtf8().size();
    return n;
}

const QStringList& calendarIds() {
    static const QStringList ids = {QString::fromLatin1(hijri::calendarIdToString(hijri::CalendarId::Jafari)),
                                    QString::fromLatin1(hijri::calendarIdToString(hijri::CalendarId::UmmAlQura)),
                                    QString::fromLatin1(hijri::calendarIdToString(hijri::CalendarId::IslamicCivil))};
    return ids;
}

const QStringList& occasionValues() {
    static const QStringList v = {QStringLiteral("auto"), QStringLiteral("normal"), QStringLiteral("shahadah"),
                                  QStringLiteral("wiladah"), QStringLiteral("eid")};
    return v;
}

/// Imam list normalisation shared by parse (lenient) and normalizeConfig: trim, drop empties, case-insensitive dedupe.
QStringList dedupedImams(const QStringList& in) {
    QStringList out;
    QSet<QString> seen;
    for (const QString& raw : in) {
        const QString s = raw.trimmed();
        if (s.isEmpty()) continue;
        const QString folded = s.toCaseFolded();
        if (seen.contains(folded)) continue;
        seen.insert(folded);
        out.append(s);
    }
    return out;
}

struct FeatureField {
    const char* name;
    bool Features::*member;
};
const std::array<FeatureField, 8>& featureFields() {
    static const std::array<FeatureField, 8> f = {{
        {"maghribPivot", &Features::maghribPivot},
        {"ramadanCountdown", &Features::ramadanCountdown},
        {"configBackup", &Features::configBackup},
        {"announcementBanner", &Features::announcementBanner},
        {"qiblaDisplay", &Features::qiblaDisplay},
        {"autoContentToday", &Features::autoContentToday},
        {"autoLaunch", &Features::autoLaunch},
        {"kioskLock", &Features::kioskLock},
    }};
    return f;
}

QJsonValue optString(const std::optional<QString>& s) { return s ? QJsonValue(*s) : QJsonValue(QJsonValue::Null); }

}  // namespace

const QStringList& locationSources() {
    // Old app: gps, phone-gps, manual, timezone. New app: city (offline list), phone (picked on the phone), import (written by 1.0.0 to 1.0.6
    // for a place taken from the old app: such a config stays valid).
    static const QStringList v = {QStringLiteral("gps"),  QStringLiteral("phone-gps"), QStringLiteral("manual"),
                                  QStringLiteral("timezone"), QStringLiteral("city"), QStringLiteral("phone"),
                                  QStringLiteral("import")};
    return v;
}

const QStringList& textSizes() {
    static const QStringList v = {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")};
    return v;
}

Config defaultConfig() { return defaultConfigFor(buildRegion()); }

Config defaultConfigFor(const RegionProfile& region) {
    Config c;
    c.location.lat = region.lat;
    c.location.lng = region.lng;
    c.location.name = region.placeNameAr;
    c.zone = region.zone;
    c.method = region.method;
    c.madhab = QStringLiteral("Shafi");
    c.fiqh = QStringLiteral("shia");
    c.calendar = region.calendar;
    c.mosqueName = kDefaultMosqueName;
    c.occasionOverride = QStringLiteral("auto");
    // The old defaultConfig() said '12' and coerce() said '24' (spec-domain defect 7); a fresh install showed '12'.
    c.clockFormat = QStringLiteral("12");
    c.textSize = QStringLiteral("large");  // large text is the default for elderly operators (DIRECTOR-VERDICT "Keep")
    return c;
}

bool operator==(const Config& a, const Config& b) { return configToJson(a) == configToJson(b); }

ParseOutcome parseConfig(const QJsonObject& j) {
    ParseOutcome out;
    Config& c = out.config;
    c = defaultConfig();
    auto issue = [&out](const QString& k) { out.issues.append(k); };

    bool pointFromFile = false;
    // location: lat/lng as a pair (one bad coordinate invalidates the point), name separately.
    if (j.contains(key("location"))) {
        const QJsonObject loc = j.value(key("location")).toObject();
        const auto lat = finiteIn(loc.value(key("lat")), -90.0, 90.0);
        const auto lng = finiteIn(loc.value(key("lng")), -180.0, 180.0);
        if (lat && lng && validLatLng(*lat, *lng)) {
            pointFromFile = true;
            c.location.lat = *lat;
            c.location.lng = *lng;
            const auto name = fileText(loc.value(key("name")), kMaxLocationName, true);
            if (name) {
                c.location.name = *name;
            } else {
                c.location.name.clear();  // keep the operator's point; a wrong name must not name the build's region
                issue(QStringLiteral("location.name"));
            }
        } else {
            issue(QStringLiteral("location"));
        }
    } else {
        issue(QStringLiteral("location"));
    }

    const QJsonValue zone = j.value(key("zone"));
    if (zone.isString() && time::isSafeZoneName(zone.toString())) c.zone = zone.toString();
    else issue(QStringLiteral("zone"));

    const QJsonValue method = j.value(key("method"));
    if (method.isString() && prayer::isValidMethodId(method.toString().toStdString())) {
        c.method = method.toString();
    } else {
        // Ruling 188: with the file's own point, the method region detection gives there (a mosque elsewhere must not get the build
        // region's method); only without a point of its own does it keep the build region's.
        if (pointFromFile) c.method = detectedMethod(c.location.lat, c.location.lng, c.method);
        issue(QStringLiteral("method"));
    }

    const QJsonValue madhab = j.value(key("madhab"));
    if (madhab == QJsonValue(QStringLiteral("Hanafi")) || madhab == QJsonValue(QStringLiteral("Shafi"))) c.madhab = madhab.toString();
    else issue(QStringLiteral("madhab"));

    const QJsonValue fiqh = j.value(key("fiqh"));
    if (fiqh == QJsonValue(QStringLiteral("sunni")) || fiqh == QJsonValue(QStringLiteral("shia"))) c.fiqh = fiqh.toString();
    else issue(QStringLiteral("fiqh"));

    const QJsonValue marja = j.value(key("marja"));
    if (marja.isString() && isMarjaId(marja.toString())) c.marja = marja.toString();
    else if (!marja.isNull() && !marja.isUndefined()) issue(QStringLiteral("marja"));

    const QJsonValue onboarding = j.value(key("onboardingCompleted"));
    if (onboarding.isBool()) c.onboardingCompleted = onboarding.toBool();
    else issue(QStringLiteral("onboardingCompleted"));

    const QJsonValue acc = j.value(key("locationAccuracyMeters"));
    if (const auto a = finiteIn(acc, 0.0, kMaxLocationAccuracyMeters)) c.locationAccuracyMeters = static_cast<int>(std::lround(*a));
    else if (!acc.isNull() && !acc.isUndefined()) issue(QStringLiteral("locationAccuracyMeters"));

    const QJsonValue src = j.value(key("locationSource"));
    if (src.isString() && locationSources().contains(src.toString())) c.locationSource = src.toString();
    else if (!src.isNull() && !src.isUndefined()) issue(QStringLiteral("locationSource"));

    const QJsonValue fixedAt = j.value(key("locationFixedAt"));
    if (fixedAt.isString() && isPrintableAscii(fixedAt.toString(), kMaxLocationFixedAt)) c.locationFixedAt = fixedAt.toString();
    else if (!fixedAt.isNull() && !fixedAt.isUndefined()) issue(QStringLiteral("locationFixedAt"));

    const QJsonValue cal = j.value(key("calendar"));
    const auto parsedCal = cal.isString() ? hijri::parseCalendarId(cal.toString().toStdString()) : std::nullopt;
    if (parsedCal) {
        c.calendar = QString::fromLatin1(hijri::calendarIdToString(parsedCal->id));
        if (parsedCal->legacy) issue(QStringLiteral("calendar"));
    } else {
        issue(QStringLiteral("calendar"));
    }

    const QJsonValue corr = j.value(key("hijriCorrection"));
    if (corr.isObject()) {
        const QJsonObject o = corr.toObject();
        const auto y = intIn(o.value(key("year")), hijri::kFirstSupportedYear, hijri::kLastSupportedYear);
        const auto m = intIn(o.value(key("month")), 1, 12);
        const auto d = intIn(o.value(key("deltaDays")), -1, 1);
        if (y && m && d && *d != 0) c.hijriCorrection = HijriCorrection{*y, *m, *d};
        else if (!(y && m && d)) issue(QStringLiteral("hijriCorrection"));
    } else if (!corr.isNull() && !corr.isUndefined()) {
        issue(QStringLiteral("hijriCorrection"));
    }

    if (const auto v = intIn(j.value(key("maghribDelayMinutes")), 0, kMaxMaghribDelay)) c.maghribDelayMinutes = *v;
    else issue(QStringLiteral("maghribDelayMinutes"));

    {
        const QJsonValue v = j.value(key("mosqueName"));
        const auto s = fileText(v, kMaxMosqueName, true);
        if (s && !s->isEmpty()) c.mosqueName = *s;
        else if (!(s && v.isString())) issue(QStringLiteral("mosqueName"));
    }

    const QJsonValue hideAsr = j.value(key("hideAsr"));
    if (hideAsr.isBool()) c.hideAsr = hideAsr.toBool();
    else issue(QStringLiteral("hideAsr"));
    const QJsonValue hideIsha = j.value(key("hideIsha"));
    if (hideIsha.isBool()) c.hideIsha = hideIsha.toBool();
    else issue(QStringLiteral("hideIsha"));

    const QJsonValue occ = j.value(key("occasionOverride"));
    if (occ.isString() && occasionValues().contains(occ.toString())) c.occasionOverride = occ.toString();
    else issue(QStringLiteral("occasionOverride"));

    const QJsonValue clock = j.value(key("clockFormat"));
    if (clock == QJsonValue(QStringLiteral("12")) || clock == QJsonValue(QStringLiteral("24"))) c.clockFormat = clock.toString();
    else issue(QStringLiteral("clockFormat"));

    {
        const QJsonObject adj = j.value(key("adjustmentsMinutes")).toObject();
        for (std::size_t i = 0; i < kPrayerKeys.size(); ++i) {
            if (const auto v = intIn(adj.value(key(kPrayerKeys[i])), kMinAdjustment, kMaxAdjustment)) c.adjustmentsMinutes[i] = *v;
            else issue(QStringLiteral("adjustmentsMinutes.") + key(kPrayerKeys[i]));
        }
    }

    if (const auto s = fileText(j.value(key("announcementText")), kMaxAnnouncement, true)) c.announcementText = *s;
    else issue(QStringLiteral("announcementText"));

    if (const auto v = intIn(j.value(key("announcementAutoHideSeconds")), 0, kMaxAnnouncementHideSeconds)) c.announcementAutoHideSeconds = *v;
    else issue(QStringLiteral("announcementAutoHideSeconds"));

    if (const auto s = fileText(j.value(key("supportContact")), kMaxSupportContact, true)) c.supportContact = *s;
    else issue(QStringLiteral("supportContact"));

    if (const auto s = fileText(j.value(key("imamName")), kMaxImamName, true)) c.imamName = *s;
    else issue(QStringLiteral("imamName"));

    {
        const QJsonValue v = j.value(key("imamList"));
        if (v.isArray()) {
            QStringList names;
            bool bad = false;
            for (const QJsonValue& e : v.toArray()) {
                const auto s = fileText(e, kMaxImamName, true);
                if (!s) {
                    bad = true;
                    continue;
                }
                names.append(*s);
            }
            names = dedupedImams(names);
            while (names.size() > kMaxImamList || utf8Bytes(names) > kMaxImamListUtf8Bytes) {
                names.removeLast();
                bad = true;
            }
            c.imamList = names;
            if (bad) issue(QStringLiteral("imamList"));
        } else {
            issue(QStringLiteral("imamList"));
        }
    }

    const QJsonValue size = j.value(key("textSize"));
    if (size.isString() && textSizes().contains(size.toString())) c.textSize = size.toString();
    else issue(QStringLiteral("textSize"));

    // Optional: every schema 3 file written before phase 7 lacks it.
    const QJsonValue update = j.value(key("update"));
    const QJsonValue updateAuto = update.toObject().value(key("auto"));
    if (updateAuto.isBool()) c.updateAuto = updateAuto.toBool();
    else if (!updateAuto.isUndefined() || !(update.isUndefined() || update.isObject())) issue(QStringLiteral("update.auto"));

    {
        const QJsonObject f = j.value(key("features")).toObject();
        for (const FeatureField& ff : featureFields()) {
            const QJsonValue v = f.value(key(ff.name));
            if (v.isBool()) c.features.*(ff.member) = v.toBool();
            else issue(QStringLiteral("features.") + key(ff.name));
        }
    }
    return out;
}

void normalizeConfig(Config& c) {
    c.location.name = c.location.name.trimmed();
    c.mosqueName = c.mosqueName.trimmed();
    if (c.mosqueName.isEmpty()) c.mosqueName = kDefaultMosqueName;
    c.announcementText = c.announcementText.trimmed();
    c.supportContact = c.supportContact.trimmed();
    c.imamName = c.imamName.trimmed();
    c.imamList = dedupedImams(c.imamList);
    if (c.hijriCorrection && c.hijriCorrection->deltaDays == 0) c.hijriCorrection.reset();
}

QStringList validateConfig(const Config& c) {
    QStringList bad;
    auto text = [&bad](const QString& k, const QString& s, int max, bool allowEmpty) {
        if (s.size() > max || s != s.trimmed() || (s.isEmpty() ? !allowEmpty : !common::isWallText(s))) bad.append(k);
    };
    if (!validLatLng(c.location.lat, c.location.lng)) bad.append(QStringLiteral("location"));
    text(QStringLiteral("location.name"), c.location.name, kMaxLocationName, true);
    if (!time::isSafeZoneName(c.zone)) bad.append(QStringLiteral("zone"));
    if (!prayer::isValidMethodId(c.method.toStdString())) bad.append(QStringLiteral("method"));
    if (c.madhab != QLatin1String("Shafi") && c.madhab != QLatin1String("Hanafi")) bad.append(QStringLiteral("madhab"));
    if (c.fiqh != QLatin1String("shia") && c.fiqh != QLatin1String("sunni")) bad.append(QStringLiteral("fiqh"));
    if (c.marja && !isMarjaId(*c.marja)) bad.append(QStringLiteral("marja"));
    if (c.locationAccuracyMeters && (*c.locationAccuracyMeters < 0 || *c.locationAccuracyMeters > kMaxLocationAccuracyMeters))
        bad.append(QStringLiteral("locationAccuracyMeters"));
    if (c.locationSource && !locationSources().contains(*c.locationSource)) bad.append(QStringLiteral("locationSource"));
    if (c.locationFixedAt && !isPrintableAscii(*c.locationFixedAt, kMaxLocationFixedAt)) bad.append(QStringLiteral("locationFixedAt"));
    if (!calendarIds().contains(c.calendar)) bad.append(QStringLiteral("calendar"));
    if (c.hijriCorrection && !validCorrection(*c.hijriCorrection)) bad.append(QStringLiteral("hijriCorrection"));
    if (c.maghribDelayMinutes < 0 || c.maghribDelayMinutes > kMaxMaghribDelay) bad.append(QStringLiteral("maghribDelayMinutes"));
    text(QStringLiteral("mosqueName"), c.mosqueName, kMaxMosqueName, false);
    if (!occasionValues().contains(c.occasionOverride)) bad.append(QStringLiteral("occasionOverride"));
    if (c.clockFormat != QLatin1String("12") && c.clockFormat != QLatin1String("24")) bad.append(QStringLiteral("clockFormat"));
    for (std::size_t i = 0; i < kPrayerKeys.size(); ++i) {
        if (c.adjustmentsMinutes[i] < kMinAdjustment || c.adjustmentsMinutes[i] > kMaxAdjustment)
            bad.append(QStringLiteral("adjustmentsMinutes.") + key(kPrayerKeys[i]));
    }
    text(QStringLiteral("announcementText"), c.announcementText, kMaxAnnouncement, true);
    if (c.announcementAutoHideSeconds < 0 || c.announcementAutoHideSeconds > kMaxAnnouncementHideSeconds)
        bad.append(QStringLiteral("announcementAutoHideSeconds"));
    text(QStringLiteral("supportContact"), c.supportContact, kMaxSupportContact, true);
    text(QStringLiteral("imamName"), c.imamName, kMaxImamName, true);
    {
        bool listBad = c.imamList.size() > kMaxImamList || utf8Bytes(c.imamList) > kMaxImamListUtf8Bytes ||
                       dedupedImams(c.imamList) != c.imamList;
        for (const QString& s : c.imamList) {
            if (s.size() > kMaxImamName || s.isEmpty() || !common::isWallText(s)) listBad = true;
        }
        if (listBad) bad.append(QStringLiteral("imamList"));
    }
    if (!textSizes().contains(c.textSize)) bad.append(QStringLiteral("textSize"));
    return bad;
}

QJsonObject configToJson(const Config& c) {
    QJsonObject j;
    j.insert(key("schemaVersion"), kSchemaVersion);
    j.insert(key("location"), QJsonObject{{key("lat"), c.location.lat}, {key("lng"), c.location.lng}, {key("name"), c.location.name}});
    j.insert(key("zone"), c.zone);
    j.insert(key("method"), c.method);
    j.insert(key("madhab"), c.madhab);
    j.insert(key("fiqh"), c.fiqh);
    j.insert(key("marja"), optString(c.marja));
    j.insert(key("onboardingCompleted"), c.onboardingCompleted);
    j.insert(key("locationAccuracyMeters"),
             c.locationAccuracyMeters ? QJsonValue(*c.locationAccuracyMeters) : QJsonValue(QJsonValue::Null));
    j.insert(key("locationSource"), optString(c.locationSource));
    j.insert(key("locationFixedAt"), optString(c.locationFixedAt));
    j.insert(key("calendar"), c.calendar);
    j.insert(key("hijriCorrection"), c.hijriCorrection ? QJsonValue(QJsonObject{{key("year"), c.hijriCorrection->year},
                                                                                {key("month"), c.hijriCorrection->month},
                                                                                {key("deltaDays"), c.hijriCorrection->deltaDays}})
                                                       : QJsonValue(QJsonValue::Null));
    j.insert(key("maghribDelayMinutes"), c.maghribDelayMinutes);
    j.insert(key("mosqueName"), c.mosqueName);
    j.insert(key("hideAsr"), c.hideAsr);
    j.insert(key("hideIsha"), c.hideIsha);
    j.insert(key("occasionOverride"), c.occasionOverride);
    j.insert(key("clockFormat"), c.clockFormat);
    QJsonObject adj;
    for (std::size_t i = 0; i < kPrayerKeys.size(); ++i) adj.insert(key(kPrayerKeys[i]), c.adjustmentsMinutes[i]);
    j.insert(key("adjustmentsMinutes"), adj);
    j.insert(key("announcementText"), c.announcementText);
    j.insert(key("announcementAutoHideSeconds"), c.announcementAutoHideSeconds);
    j.insert(key("supportContact"), c.supportContact);
    j.insert(key("imamName"), c.imamName);
    j.insert(key("imamList"), QJsonArray::fromStringList(c.imamList));
    j.insert(key("textSize"), c.textSize);
    j.insert(key("update"), QJsonObject{{key("auto"), c.updateAuto}});
    QJsonObject f;
    for (const FeatureField& ff : featureFields()) f.insert(key(ff.name), c.features.*(ff.member));
    j.insert(key("features"), f);
    return j;
}

QByteArray serializeConfig(const Config& c) { return QJsonDocument(configToJson(c)).toJson(QJsonDocument::Indented); }

std::optional<double> schemaVersionOf(const QJsonObject& json) {
    const QJsonValue v = json.value(key("schemaVersion"));
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!std::isfinite(d) || d != std::floor(d) || d < 1) return std::nullopt;
    return d;
}

storage::Verdict judgeConfigBytes(const QByteArray& bytes, int minReadableVersion) {
    if (bytes.size() > kMaxFileBytes) return storage::Verdict::Corrupt;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return storage::Verdict::Corrupt;
    const auto version = schemaVersionOf(doc.object());
    if (!version || *version < minReadableVersion) return storage::Verdict::Corrupt;
    if (*version > kSchemaVersion) return storage::Verdict::KeepUntouched;
    return storage::Verdict::Intact;
}

}  // namespace mithnah::config
