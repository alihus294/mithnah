#include "legacy_import/legacy_config.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "legacy_import/detail/js_value.h"
#include "legacy_import/errors.h"
#include "prayer/methods.h"

namespace mithnah::legacy_import {

namespace {

using detail::jsNumber;
using detail::jsRound;
using detail::jsTrim;

constexpr double kCurrentLegacySchema = 2;  // CURRENT_SCHEMA_VERSION of the old config.js
constexpr int kMaxLegacyChars = 1024 * 1024;  // load(): raw.length > 1024 * 1024 (UTF-16 units of the decoded text)

// The old defaultConfig() fallbacks that coerce() uses.
const QString kDefaultMosqueName = QStringLiteral("مئذنة");

// defaultFeatures() of the old defaults.js, kLegacyFeatures order.
constexpr std::array<bool, 10> kDefaultFeatures = {true, false, true, false, false, false, false, false, true, true};

// CALENDAR_IDS of the old src/main/hijri/calendars.js.
bool isOldCalendarId(const QJsonValue& v) {
    if (!v.isString()) return false;
    static const QSet<QString> ids = {QStringLiteral("jafari"), QStringLiteral("umm-al-qura"), QStringLiteral("islamic-civil"),
                                      QStringLiteral("islamic-tbla"), QStringLiteral("intl-islamic")};
    return ids.contains(v.toString());
}

double intOr(const QJsonValue& v, double fallback) {
    const double n = jsNumber(v);
    return std::isfinite(n) ? jsRound(n) : fallback;
}

double clampInt(const QJsonValue& v, double min, double max, double fallback) {
    const double n = jsNumber(v);
    if (!std::isfinite(n)) return fallback;
    return std::max(min, std::min(max, jsRound(n)));
}

double finiteOr(const QJsonValue& v, double fallback) {
    const double n = jsNumber(v);
    return std::isfinite(n) ? n : fallback;
}

// `obj?.a?.b`: a member of a value that is an object; anything else (array, string, null, missing) has no such member here because
// coerce() only reads names that no JSON array/string/Object.prototype member carries.
QJsonValue member(const QJsonValue& v, const char* key) {
    if (!v.isObject()) return QJsonValue(QJsonValue::Undefined);
    return v.toObject().value(QLatin1String(key));
}

// typeof raw !== 'string' ? fallback : raw.trim().slice(0, max)
QString trimmedSlice(const QJsonValue& v, int max, const QString& fallback) {
    if (!v.isString()) return fallback;
    return jsTrim(v.toString()).left(max);
}

}  // namespace

bool LegacyView::feature(const char* key) const {
    for (std::size_t i = 0; i < kLegacyFeatures.size(); ++i) {
        if (std::strcmp(kLegacyFeatures[i], key) == 0) return features[i];
    }
    return false;
}

common::Result<LegacyView> parseLegacyConfig(const QByteArray& bytes) {
    const QString text = QString::fromUtf8(bytes);
    if (text.size() > kMaxLegacyChars) {
        return common::Error{kErrTooLarge, "legacy config is " + std::to_string(text.size()) + " characters, the old app read at most "
                                               + std::to_string(kMaxLegacyChars)};
    }
    // fs.readFile(..., 'utf8') keeps a byte order mark and JSON.parse refuses it; QJsonDocument would not, so check explicitly.
    if (bytes.startsWith("\xEF\xBB\xBF")) return common::Error{kErrCorrupt, "legacy config starts with a byte order mark"};
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return common::Error{kErrCorrupt, "legacy config is not JSON: " + parseError.errorString().toStdString() + " at offset "
                                              + std::to_string(parseError.offset)};
    }
    if (!doc.isObject()) return common::Error{kErrCorrupt, "legacy config top level is not an object"};
    const QJsonObject obj = doc.object();
    const QJsonValue o(obj);

    // migrate(): version = Number(obj?.schemaVersion) || 0
    double version = jsNumber(obj.value(QLatin1String("schemaVersion")));
    if (std::isnan(version)) version = 0;
    if (version > kCurrentLegacySchema) {
        return common::Error{kErrFutureSchema, "legacy config schemaVersion is newer than 2"};
    }

    LegacyView v;
    v.sourceSchemaVersion = version;
    const QJsonValue location = obj.value(QLatin1String("location"));
    v.lat = finiteOr(member(location, "lat"), 32.0256);
    v.lng = finiteOr(member(location, "lng"), 44.3269);
    const QJsonValue name = member(location, "name");
    v.locationName = name.isString() ? name.toString() : QStringLiteral("Najaf");

    // isValidMethodId(obj.method) ? obj.method : defaultConfig().method (the default location Najaf resolves to Jafari).
    const QJsonValue method = obj.value(QLatin1String("method"));
    v.method = method.isString() && prayer::isValidMethodId(method.toString().toStdString()) ? method.toString()
                                                                                            : QStringLiteral("Jafari");
    v.madhab = obj.value(QLatin1String("madhab")) == QJsonValue(QStringLiteral("Hanafi")) ? QStringLiteral("Hanafi")
                                                                                         : QStringLiteral("Shafi");
    v.fiqh = obj.value(QLatin1String("fiqh")) == QJsonValue(QStringLiteral("sunni")) ? QStringLiteral("sunni")
                                                                                    : QStringLiteral("shia");
    const QJsonValue marja = obj.value(QLatin1String("marja"));
    if (marja.isString()) v.marja = marja.toString();
    v.onboardingCompleted = obj.value(QLatin1String("onboardingCompleted")) == QJsonValue(true);

    const QJsonValue accuracy = obj.value(QLatin1String("locationAccuracyMeters"));
    if (!accuracy.isNull() && !accuracy.isUndefined()) {
        const double n = jsNumber(accuracy);
        if (std::isfinite(n) && n >= 0) v.locationAccuracyMeters = jsRound(n);
    }
    const QJsonValue source = obj.value(QLatin1String("locationSource"));
    if (source.isString()) v.locationSource = source.toString();
    const QJsonValue fixedAt = obj.value(QLatin1String("locationFixedAt"));
    if (fixedAt.isString()) v.locationFixedAt = fixedAt.toString();

    const QJsonValue calendar = obj.value(QLatin1String("calendar"));
    v.calendar = isOldCalendarId(calendar) ? calendar.toString() : QStringLiteral("jafari");
    v.calendarDayOffset = intOr(obj.value(QLatin1String("calendarDayOffset")), 0);
    v.maghribDelayMinutes = clampInt(obj.value(QLatin1String("maghribDelayMinutes")), 0, 60, 0);

    const QString mosque = trimmedSlice(obj.value(QLatin1String("mosqueName")), 120, QString());
    v.mosqueName = mosque.isEmpty() ? kDefaultMosqueName : mosque;
    v.hideAsr = obj.value(QLatin1String("hideAsr")) == QJsonValue(true);
    v.hideIsha = obj.value(QLatin1String("hideIsha")) == QJsonValue(true);
    const QJsonValue occasion = obj.value(QLatin1String("occasionOverride"));
    const QString occ = occasion.isString() ? occasion.toString() : QString();
    v.occasionOverride = (occ == QLatin1String("normal") || occ == QLatin1String("shahadah") || occ == QLatin1String("wiladah")
                          || occ == QLatin1String("eid"))
                             ? occ
                             : QStringLiteral("auto");
    v.clockFormat = obj.value(QLatin1String("clockFormat")) == QJsonValue(QStringLiteral("12")) ? QStringLiteral("12")
                                                                                              : QStringLiteral("24");
    const QJsonValue adjustments = obj.value(QLatin1String("adjustmentsMinutes"));
    for (std::size_t i = 0; i < kLegacyPrayers.size(); ++i) v.adjustments[i] = intOr(member(adjustments, kLegacyPrayers[i]), 0);

    v.announcementText = trimmedSlice(obj.value(QLatin1String("announcementText")), 240, QString());
    v.announcementAutoHideSeconds = clampInt(obj.value(QLatin1String("announcementAutoHideSeconds")), 0, 3600, 0);
    v.supportContact = trimmedSlice(obj.value(QLatin1String("supportContact")), 200, QString());
    v.imamName = trimmedSlice(obj.value(QLatin1String("imamName")), 120, QString());

    const QJsonValue imams = obj.value(QLatin1String("imamList"));
    if (imams.isArray()) {
        QSet<QString> seen;
        int totalBytes = 0;
        for (const QJsonValue& e : imams.toArray()) {
            if (!e.isString()) continue;
            const QString s = jsTrim(e.toString()).left(120);
            if (s.isEmpty()) continue;
            const QString key = s.toLower();
            if (seen.contains(key)) continue;
            const int byteGuess = s.size() * 4;
            if (totalBytes + byteGuess > 16 * 1024) break;
            totalBytes += byteGuess;
            seen.insert(key);
            v.imamList.append(s);
            if (v.imamList.size() >= 40) break;
        }
    }

    const QJsonValue pin = obj.value(QLatin1String("settingsPinHash"));
    if (pin.isString()) {
        static const QRegularExpression scryptFormat(QStringLiteral("^[0-9a-f]{16,64}\\$[0-9a-f]{128}$"),
                                                     QRegularExpression::CaseInsensitiveOption);
        v.settingsPinHashPresent = scryptFormat.match(jsTrim(pin.toString())).hasMatch();
    }

    const QJsonValue features = obj.value(QLatin1String("features"));
    v.features = kDefaultFeatures;
    for (std::size_t i = 0; i < kLegacyFeatures.size(); ++i) {
        const QJsonValue f = member(features, kLegacyFeatures[i]);
        if (f.isBool()) v.features[i] = f.toBool();
    }
    // migrate() v1 -> v2 forced largeText on for every file below schema 2 (whatever its features held).
    if (version < kCurrentLegacySchema) v.features[kLegacyFeatures.size() - 1] = true;
    return v;
}

QJsonObject legacyViewToJson(const LegacyView& v) {
    QJsonObject o;
    o.insert(QStringLiteral("schemaVersion"), 2);
    o.insert(QStringLiteral("location"), QJsonObject{{QStringLiteral("lat"), v.lat},
                                                      {QStringLiteral("lng"), v.lng},
                                                      {QStringLiteral("name"), v.locationName}});
    o.insert(QStringLiteral("method"), v.method);
    o.insert(QStringLiteral("madhab"), v.madhab);
    o.insert(QStringLiteral("fiqh"), v.fiqh);
    o.insert(QStringLiteral("marja"), v.marja ? QJsonValue(*v.marja) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("onboardingCompleted"), v.onboardingCompleted);
    o.insert(QStringLiteral("locationAccuracyMeters"),
             v.locationAccuracyMeters ? QJsonValue(*v.locationAccuracyMeters) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("locationSource"), v.locationSource ? QJsonValue(*v.locationSource) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("locationFixedAt"), v.locationFixedAt ? QJsonValue(*v.locationFixedAt) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("calendar"), v.calendar);
    o.insert(QStringLiteral("calendarDayOffset"), v.calendarDayOffset);
    o.insert(QStringLiteral("maghribDelayMinutes"), v.maghribDelayMinutes);
    o.insert(QStringLiteral("mosqueName"), v.mosqueName);
    o.insert(QStringLiteral("hideAsr"), v.hideAsr);
    o.insert(QStringLiteral("hideIsha"), v.hideIsha);
    o.insert(QStringLiteral("occasionOverride"), v.occasionOverride);
    o.insert(QStringLiteral("clockFormat"), v.clockFormat);
    QJsonObject adj;
    for (std::size_t i = 0; i < kLegacyPrayers.size(); ++i) adj.insert(QLatin1String(kLegacyPrayers[i]), v.adjustments[i]);
    o.insert(QStringLiteral("adjustmentsMinutes"), adj);
    o.insert(QStringLiteral("announcementText"), v.announcementText);
    o.insert(QStringLiteral("announcementAutoHideSeconds"), v.announcementAutoHideSeconds);
    o.insert(QStringLiteral("supportContact"), v.supportContact);
    o.insert(QStringLiteral("imamName"), v.imamName);
    o.insert(QStringLiteral("imamList"), QJsonArray::fromStringList(v.imamList));
    o.insert(QStringLiteral("settingsPinHashPresent"), v.settingsPinHashPresent);
    QJsonObject f;
    for (std::size_t i = 0; i < kLegacyFeatures.size(); ++i) f.insert(QLatin1String(kLegacyFeatures[i]), v.features[i]);
    o.insert(QStringLiteral("features"), f);
    return o;
}

}  // namespace mithnah::legacy_import
