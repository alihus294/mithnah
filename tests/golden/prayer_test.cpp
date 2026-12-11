// Golden test of core/prayer against every committed prayer fixture (tests/golden/NOTES.md):
//   layer 1  prayer-<Method>.json.gz   raw adhan 4.4.3, 74 cities x 156 dates x {None, Nearest} x 8 columns, all 15 methods
//   layer 2  legacy-*.json             the old calculator: calc, maghrib delay, adjustments, polar guard, Auto region, next prayer
// Zero tolerance: every value is compared as the exact toISOString() text. Mismatches are counted and the first ones printed.
// Nothing here depends on the machine's time zone: inputs are civil dates, outputs UTC instants.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QtTest>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "common/civil_date.h"
#include "gzip_reader.h"
#include "prayer/adhan_port.h"
#include "prayer/methods.h"
#include "prayer/prayer_service.h"
#include "prayer/regions.h"

using namespace mithnah;
using prayer::adhan::JsDate;

namespace {

QString isoOf(common::UtcMs t) {
    const common::CivilDateTime f = common::utcFieldsFromUtcMs(t);
    char buf[40];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", f.date.y, f.date.m, f.date.d, f.hour, f.minute, f.second,
                  f.millisecond);
    return QString::fromLatin1(buf);
}

/// A JSON value as the fixture writes a Date: ISO text or null.
QJsonValue jsonOf(JsDate d) { return d.valid() ? QJsonValue(isoOf(*d.utc())) : QJsonValue(QJsonValue::Null); }

std::optional<common::CivilDate> parseYmd(const QString& s) {
    const QStringList p = s.split(QLatin1Char('-'));
    if (p.size() != 3) return std::nullopt;
    bool a = false, b = false, c = false;
    common::CivilDate d{p[0].toInt(&a), p[1].toInt(&b), p[2].toInt(&c)};
    if (!a || !b || !c || !common::isValid(d)) return std::nullopt;
    return d;
}

std::optional<common::UtcMs> parseIso(const QString& s) {
    // YYYY-MM-DDTHH:MM:SS.mmmZ
    if (s.size() != 24 || s[10] != QLatin1Char('T') || s[23] != QLatin1Char('Z')) return std::nullopt;
    const auto d = parseYmd(s.left(10));
    if (!d) return std::nullopt;
    common::CivilDateTime f;
    f.date = *d;
    f.hour = s.mid(11, 2).toInt();
    f.minute = s.mid(14, 2).toInt();
    f.second = s.mid(17, 2).toInt();
    f.millisecond = s.mid(20, 3).toInt();
    return common::utcMsFromUtcFields(f);
}

QJsonDocument readJson(const QString& path, bool gz) {
    QByteArray raw;
    if (gz) {
        QString err;
        if (!testing::gunzipFile(path, raw, err)) qFatal("%s: %s", qPrintable(path), qPrintable(err));
    } else {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) qFatal("cannot open %s", qPrintable(path));
        raw = f.readAll();
    }
    QJsonParseError pe{};
    QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (pe.error != QJsonParseError::NoError) qFatal("%s: %s", qPrintable(path), qPrintable(pe.errorString()));
    return doc;
}

QString golden(const char* name) { return QStringLiteral(MITHNAH_GOLDEN_DIR "/") + QLatin1String(name); }

/// Number from a fixture field: JSON number, or the strings "NaN" / "Infinity" / "-Infinity" the generator writes. Anything else
/// (the legacy `lat: "32"` string case) cannot be expressed through the typed C++ API: nullopt.
std::optional<double> numberOf(const QJsonValue& v) {
    if (v.isDouble()) return v.toDouble();
    if (v.isString()) {
        const QString s = v.toString();
        if (s == QLatin1String("NaN")) return std::numeric_limits<double>::quiet_NaN();
        if (s == QLatin1String("Infinity")) return std::numeric_limits<double>::infinity();
        if (s == QLatin1String("-Infinity")) return -std::numeric_limits<double>::infinity();
    }
    return std::nullopt;
}

/// QCOMPARE on doubles is fuzzy (qFuzzyCompare); exactness is checked on the bit pattern.
quint64 bitsOf(double d) {
    quint64 b;
    std::memcpy(&b, &d, sizeof b);
    return b;
}
#define QCOMPARE_EXACT(actual, expected) QCOMPARE(bitsOf(actual), bitsOf(expected))

struct Tally {
    long compared = 0;
    long mismatches = 0;
    void mismatch(const QString& what) {
        if (mismatches < 25) qWarning("MISMATCH %s", qPrintable(what));
        ++mismatches;
    }
    void check(const QJsonValue& got, const QJsonValue& want, const QString& where) {
        ++compared;
        if (got != want) {
            mismatch(where + QStringLiteral(" got=") + (got.isNull() ? QStringLiteral("null") : got.toString()) +
                     QStringLiteral(" want=") + (want.isNull() ? QStringLiteral("null") : want.toString()));
        }
    }
};

const char* const kSix[6] = {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"};

QString legacyCode(const QString& code) {
    if (code == QLatin1String("BAD_LOCATION")) return QString::fromLatin1(prayer::errors::kBadLocation);
    if (code == QLatin1String("BAD_METHOD")) return QString::fromLatin1(prayer::errors::kBadMethod);
    if (code == QLatin1String("BAD_DATE")) return QString::fromLatin1(prayer::errors::kBadDate);
    if (code == QLatin1String("POLAR_LAT")) return QString::fromLatin1(prayer::errors::kPolarLatitude);
    if (code == QLatin1String("INVALID_RESULT")) return QString::fromLatin1(prayer::errors::kInvalidResult);
    return QStringLiteral("?") + code;
}

}  // namespace

class PrayerGolden : public QObject {
    Q_OBJECT

private:
    std::optional<prayer::RegionTable> regions_;
    // Counters reported at the end (the numbers in the work report come from this output).
    long legacyCompared_ = 0;
    long legacyMismatches_ = 0;
    long legacyDateFieldNotCompared_ = 0;
    long stringLatitudeNotExpressible_ = 0;
    long autoTypeErrorResolved_ = 0;
    long guardHitsOnLegacySuccess_ = 0;

    /// Runs one legacy calculateForDate case through the service and compares outcome + every time.
    void legacyCase(const QJsonObject& c, const QString& where, Tally& t) {
        const auto lat = numberOf(c.value(QLatin1String("lat")));
        const auto lng = numberOf(c.value(QLatin1String("lng")));
        if (!lat || !lng) {  // `lat: "32"` (a JS string): a typed double API cannot receive it
            ++stringLatitudeNotExpressible_;
            QCOMPARE(c.value(QLatin1String("error")).toObject().value(QLatin1String("code")).toString(), QStringLiteral("BAD_LOCATION"));
            return;
        }
        prayer::DayRequest r;
        r.latitude = *lat;
        r.longitude = *lng;
        const auto date = parseYmd(c.value(QLatin1String("date")).toString());
        r.date = date ? *date : common::CivilDate{0, 0, 0};  // "not-a-date" -> an invalid civil date
        r.method = c.value(QLatin1String("method")).toString().toStdString();
        // calculator.js: madhab === 'Hanafi' ? Hanafi : Shafi
        r.madhab = c.value(QLatin1String("madhab")).toString() == QLatin1String("Hanafi") ? prayer::adhan::Madhab::Hanafi
                                                                                         : prayer::adhan::Madhab::Shafi;
        const QJsonObject adj = c.value(QLatin1String("adjustmentsMinutes")).toObject();
        r.adjustments.fajr = adj.value(QLatin1String("fajr")).toDouble(0);
        r.adjustments.sunrise = adj.value(QLatin1String("sunrise")).toDouble(0);
        r.adjustments.dhuhr = adj.value(QLatin1String("dhuhr")).toDouble(0);
        r.adjustments.asr = adj.value(QLatin1String("asr")).toDouble(0);
        r.adjustments.maghrib = adj.value(QLatin1String("maghrib")).toDouble(0);
        r.adjustments.isha = adj.value(QLatin1String("isha")).toDouble(0);
        if (c.contains(QLatin1String("maghribDelayMinutes"))) {
            const auto d = numberOf(c.value(QLatin1String("maghribDelayMinutes")));
            QVERIFY2(d.has_value(), qPrintable(where));
            r.maghribDelayMinutes = *d;
        }
        if (c.contains(QLatin1String("legacyDateField"))) ++legacyDateFieldNotCompared_;

        const common::Result<prayer::PrayerDay> got = prayer::calculateDay(r, *regions_);
        const QJsonObject err = c.value(QLatin1String("error")).toObject();
        if (!err.isEmpty()) {
            ++t.compared;
            if (err.value(QLatin1String("name")).toString() == QLatin1String("TypeError") && r.method == "Auto") {
                // The old calculator crashed on "Auto" (it expected cache.js to resolve it first). The service resolves it, like the
                // old app as a whole did. Checked: same result as the region's method.
                ++autoTypeErrorResolved_;
                prayer::DayRequest resolved = r;
                resolved.method = prayer::resolveMethod("Auto", r.latitude, r.longitude, *regions_);
                const auto viaMethod = prayer::calculateDay(resolved, *regions_);
                if (!got.ok() || !viaMethod.ok() || got.value().fajr != viaMethod.value().fajr ||
                    got.value().maghrib != viaMethod.value().maghrib) {
                    t.mismatch(where + QStringLiteral(" Auto not resolved like its region method"));
                }
                return;
            }
            const QString wantCode = legacyCode(err.value(QLatin1String("code")).toString());
            if (got.ok()) {
                t.mismatch(where + QStringLiteral(" expected error ") + wantCode + QStringLiteral(", got success"));
                return;
            }
            if (QString::fromStdString(got.error().code) != wantCode) {
                t.mismatch(where + QStringLiteral(" error code ") + QString::fromStdString(got.error().code) + QStringLiteral(" want ") +
                           wantCode);
                return;
            }
            if (wantCode == QLatin1String(prayer::errors::kInvalidResult)) {
                // which time was invalid: "invalid <key> time" in the old message
                const QString msg = err.value(QLatin1String("message")).toString();
                const int a = msg.indexOf(QLatin1String("invalid ")) + 8;
                const QString key = msg.mid(a, msg.indexOf(QLatin1Char(' '), a) - a);
                if (!QString::fromStdString(got.error().message).contains(QStringLiteral("invalid ") + key + QLatin1Char(' '))) {
                    t.mismatch(where + QStringLiteral(" invalid-result key differs: ") + QString::fromStdString(got.error().message));
                }
            }
            return;
        }
        if (!got.ok()) {
            if (got.error().code == prayer::errors::kOutOfOrder && !c.contains(QLatin1String("adjustmentsMinutes"))) {
                // Validity guard by design (Phase 3 ruling 1): the old app showed these times although asr is before dhuhr or after
                // sunset. Accepted only when the old output itself shows that (rounded asr < rounded dhuhr implies the unrounded
                // order, rounding being monotonic; maghrib >= sunset stands in for the sunset the old output lacks).
                ++t.compared;
                const QJsonObject want = c.value(QLatin1String("timesIso")).toObject();
                const QString asr = want.value(QLatin1String("asr")).toString();
                const bool garbage = asr < want.value(QLatin1String("dhuhr")).toString() || asr > want.value(QLatin1String("maghrib")).toString();
                if (!garbage) {
                    t.mismatch(where + QStringLiteral(" guard fired although the old asr lies between dhuhr and maghrib"));
                } else {
                    ++guardHitsOnLegacySuccess_;
                    qInfo("validity guard (expected) %s: old asr=%s dhuhr=%s", qPrintable(where), qPrintable(asr),
                          qPrintable(want.value(QLatin1String("dhuhr")).toString()));
                }
                return;
            }
            t.mismatch(where + QStringLiteral(" expected success, got ") + QString::fromStdString(got.error().code));
            return;
        }
        const prayer::PrayerDay& d = got.value();
        const QJsonObject want = c.value(QLatin1String("timesIso")).toObject();
        const common::UtcMs six[6] = {d.fajr, d.sunrise, d.dhuhr, d.asr, d.maghrib, d.isha};
        for (int i = 0; i < 6; ++i) t.check(isoOf(six[i]), want.value(QLatin1String(kSix[i])), where + QLatin1Char(' ') + kSix[i]);
        t.check(d.midnight ? QJsonValue(isoOf(*d.midnight)) : QJsonValue(QJsonValue::Undefined), want.value(QLatin1String("midnight")),
                where + QStringLiteral(" midnight"));
        if (c.contains(QLatin1String("method")) && QString::fromStdString(d.method) != c.value(QLatin1String("method")).toString()) {
            t.mismatch(where + QStringLiteral(" method"));
        }
    }

    void legacyFile(const char* name, int expectedCases) {
        const QJsonObject root = readJson(golden(name), false).object();
        const QJsonArray cases = root.value(QLatin1String("cases")).toArray();
        QCOMPARE(cases.size(), expectedCases);
        Tally t;
        for (int i = 0; i < cases.size(); ++i) {
            const QJsonObject c = cases[i].toObject();
            legacyCase(c, QStringLiteral("%1#%2 %3 %4 %5").arg(QLatin1String(name)).arg(i).arg(c.value(QLatin1String("city")).toString(),
                       c.value(QLatin1String("method")).toString(), c.value(QLatin1String("date")).toString()), t);
        }
        qInfo("%s: cases=%d compared=%ld mismatches=%ld", name, int(cases.size()), t.compared, t.mismatches);
        legacyCompared_ += t.compared;
        legacyMismatches_ += t.mismatches;
        QCOMPARE(t.mismatches, 0L);
    }

private slots:
    void initTestCase() {
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/data/regions.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        auto table = prayer::RegionTable::fromJson(f.readAll());
        QVERIFY2(table.ok(), table.ok() ? "" : table.error().message.c_str());
        regions_ = table.value();
    }

    // ---- layer 1: raw adhan ---------------------------------------------------------------------------------------------------
    void layer1_data() {
        QTest::addColumn<QString>("method");
        for (const std::string& id : prayer::concreteMethodIds()) QTest::newRow(id.c_str()) << QString::fromStdString(id);
    }

    void layer1() {
        QFETCH(QString, method);
        const QJsonObject root = readJson(golden(("prayer-" + method.toStdString() + ".json.gz").c_str()), true).object();
        QCOMPARE(root.value(QLatin1String("adhan")).toString(), QStringLiteral("4.4.3"));
        QCOMPARE(root.value(QLatin1String("methodId")).toString(), method);

        // The fixture header records the factory output: it must equal methods.cpp field by field.
        const auto params = prayer::methodParameters(method.toStdString());
        QVERIFY(params.has_value());
        const QJsonObject hp = root.value(QLatin1String("params")).toObject();
        QCOMPARE(hp.value(QLatin1String("method")).toString(), QString::fromStdString(params->method));
        QCOMPARE_EXACT(hp.value(QLatin1String("fajrAngle")).toDouble(), params->fajrAngle);
        QCOMPARE_EXACT(hp.value(QLatin1String("ishaAngle")).toDouble(), params->ishaAngle);
        QCOMPARE_EXACT(hp.value(QLatin1String("ishaInterval")).toDouble(), params->ishaInterval);
        QCOMPARE_EXACT(hp.value(QLatin1String("maghribAngle")).toDouble(), params->maghribAngle);
        QCOMPARE(hp.value(QLatin1String("highLatitudeRule")).toString(), QStringLiteral("middleofthenight"));
        QCOMPARE(hp.value(QLatin1String("polarCircleResolution")).toString(), QStringLiteral("Unresolved"));
        QCOMPARE(hp.value(QLatin1String("shafaq")).toString(), QStringLiteral("general"));
        const QJsonObject ma = hp.value(QLatin1String("methodAdjustments")).toObject();
        QCOMPARE_EXACT(ma.value(QLatin1String("fajr")).toDouble(), params->methodAdjustments.fajr);
        QCOMPARE_EXACT(ma.value(QLatin1String("sunrise")).toDouble(), params->methodAdjustments.sunrise);
        QCOMPARE_EXACT(ma.value(QLatin1String("dhuhr")).toDouble(), params->methodAdjustments.dhuhr);
        QCOMPARE_EXACT(ma.value(QLatin1String("asr")).toDouble(), params->methodAdjustments.asr);
        QCOMPARE_EXACT(ma.value(QLatin1String("maghrib")).toDouble(), params->methodAdjustments.maghrib);
        QCOMPARE_EXACT(ma.value(QLatin1String("isha")).toDouble(), params->methodAdjustments.isha);

        const QJsonArray dates = root.value(QLatin1String("dates")).toArray();
        const QJsonArray cities = root.value(QLatin1String("cities")).toArray();
        QCOMPARE(dates.size(), 156);
        QCOMPARE(cities.size(), 74);
        const QStringList columns = root.value(QLatin1String("columns")).toVariant().toStringList();
        QCOMPARE(columns, (QStringList{QStringLiteral("fajr"), QStringLiteral("sunrise"), QStringLiteral("dhuhr"), QStringLiteral("asr"),
                                       QStringLiteral("asrHanafi"), QStringLiteral("sunset"), QStringLiteral("maghrib"),
                                       QStringLiteral("isha")}));

        Tally t;
        const struct {
            const char* key;
            prayer::adhan::Rounding rounding;
        } roundings[] = {{"none", prayer::adhan::Rounding::None}, {"nearest", prayer::adhan::Rounding::Nearest}};
        for (const QJsonValue& cv : cities) {
            const QJsonObject city = cv.toObject();
            const prayer::adhan::Coordinates coords{city.value(QLatin1String("lat")).toDouble(), city.value(QLatin1String("lng")).toDouble()};
            for (const auto& rk : roundings) {
                const QJsonArray rows = city.value(QLatin1String(rk.key)).toArray();
                QCOMPARE(rows.size(), dates.size());
                for (int i = 0; i < dates.size(); ++i) {
                    const auto date = parseYmd(dates[i].toString());
                    QVERIFY(date.has_value());
                    prayer::adhan::CalculationParameters p = *params;
                    p.rounding = rk.rounding;
                    p.madhab = prayer::adhan::Madhab::Shafi;
                    const prayer::adhan::PrayerTimes shafi(coords, *date, p);
                    p.madhab = prayer::adhan::Madhab::Hanafi;
                    const prayer::adhan::PrayerTimes hanafi(coords, *date, p);
                    const JsDate got[8] = {shafi.fajr, shafi.sunrise, shafi.dhuhr, shafi.asr, hanafi.asr, shafi.sunset, shafi.maghrib, shafi.isha};
                    const QJsonArray row = rows[i].toArray();
                    QCOMPARE(row.size(), 8);
                    for (int k = 0; k < 8; ++k) {
                        t.check(jsonOf(got[k]), row[k],
                                QStringLiteral("%1/%2/%3/%4/%5").arg(method, city.value(QLatin1String("id")).toString(), dates[i].toString(),
                                                                     QLatin1String(rk.key), columns[k]));
                    }
                }
            }
        }
        qInfo("layer1 %s: compared=%ld mismatches=%ld", qPrintable(method), t.compared, t.mismatches);
        QCOMPARE(t.compared, 74L * 156 * 2 * 8);
        QCOMPARE(t.mismatches, 0L);
    }

    // ---- validity guard at Tromso (Phase 3 ruling 1) --------------------------------------------------------------------------
    // Through the service (Shafi, the method's default rounding): every Tromso day is either refused by the polar guard (14
    // methods), or for MoonsightingCommittee "unavailable" exactly when adhan's own UNROUNDED times (the fixture's `none` rows)
    // have a missing value, asr before dhuhr or asr after sunset, and otherwise computed exactly as adhan (the `nearest` rows).
    void tromsoGuard() {
        long polar = 0, outOfOrder = 0, invalid = 0, ok = 0;
        for (const std::string& id : prayer::concreteMethodIds()) {
            const QJsonObject root = readJson(golden(("prayer-" + id + ".json.gz").c_str()), true).object();
            const QJsonArray dates = root.value(QLatin1String("dates")).toArray();
            QJsonObject tromso;
            for (const QJsonValue& cv : root.value(QLatin1String("cities")).toArray()) {
                if (cv.toObject().value(QLatin1String("id")).toString() == QLatin1String("tromso")) tromso = cv.toObject();
            }
            QVERIFY(!tromso.isEmpty());
            const QJsonArray rows = tromso.value(QLatin1String("nearest")).toArray();
            const QJsonArray raw = tromso.value(QLatin1String("none")).toArray();
            for (int i = 0; i < dates.size(); ++i) {
                prayer::DayRequest r;
                r.latitude = tromso.value(QLatin1String("lat")).toDouble();
                r.longitude = tromso.value(QLatin1String("lng")).toDouble();
                r.date = *parseYmd(dates[i].toString());
                r.method = id;
                const auto got = prayer::calculateDay(r, *regions_);
                QVERIFY(!got.ok() || id == "MoonsightingCommittee");
                if (id != "MoonsightingCommittee") {
                    QCOMPARE(QString::fromStdString(got.error().code), QString::fromLatin1(prayer::errors::kPolarLatitude));
                    QVERIFY(prayer::isUnavailableAtLocation(got.error()));
                    ++polar;
                    continue;
                }
                // Columns fajr,sunrise,dhuhr,asr(Shafi),asrHanafi,sunset,maghrib,isha = 0..7
                const QJsonArray row = rows[i].toArray();
                const QJsonArray un = raw[i].toArray();
                const int idx[6] = {0, 1, 2, 3, 6, 7};
                bool anyNull = un[5].isNull();
                for (int k = 0; k < 6; ++k) anyNull = anyNull || row[idx[k]].isNull() || un[idx[k]].isNull();
                const bool garbage = !anyNull && (un[3].toString() < un[2].toString() || un[3].toString() > un[5].toString());
                if (anyNull) {
                    QVERIFY2(!got.ok() && got.error().code == prayer::errors::kInvalidResult, qPrintable(dates[i].toString()));
                    QVERIFY(prayer::isUnavailableAtLocation(got.error()));
                    ++invalid;
                } else if (garbage) {
                    QVERIFY2(!got.ok() && got.error().code == prayer::errors::kOutOfOrder, qPrintable(dates[i].toString()));
                    QVERIFY(prayer::isUnavailableAtLocation(got.error()));
                    ++outOfOrder;
                } else {
                    QVERIFY2(got.ok(), qPrintable(dates[i].toString()));
                    const common::UtcMs six[6] = {got.value().fajr, got.value().sunrise, got.value().dhuhr,
                                                  got.value().asr, got.value().maghrib, got.value().isha};
                    for (int k = 0; k < 6; ++k) QCOMPARE(isoOf(six[k]), row[idx[k]].toString());
                    ++ok;
                }
            }
        }
        qInfo("tromso: polar_latitude=%ld out_of_order=%ld invalid_result=%ld computed=%ld", polar, outOfOrder, invalid, ok);
        QCOMPARE(polar, 14L * 156);
        QCOMPARE(outOfOrder + invalid + ok, 156L);
        QVERIFY(outOfOrder > 0);  // the guard is exercised, not vacuous
        QVERIFY(invalid > 0);
    }

    // ---- Phase 3 ruling 1: no fixture place at or below 65 deg is ever "unavailable" -----------------------------------------
    // Every layer-1 city with |lat| <= 65 on its 156 fixture dates, plus, for the cities at 45..65 deg and the high-latitude places
    // of the Phase 2 review (F1: the strict guard on rounded times called days there "unavailable"), EVERY day of 2026..2028; all 15
    // methods, both madhabs, through the service with the method's defaults. Not one unavailable day is allowed.
    void noUnavailableDayAtOrBelow65() {
        struct Place {
            QString id;
            double lat, lng;
        };
        std::vector<Place> dense;  // every day of 2026..2028
        std::vector<Place> fixtureOnly;
        {
            const QJsonObject root = readJson(golden("prayer-Jafari.json.gz"), true).object();
            for (const QJsonValue& cv : root.value(QLatin1String("cities")).toArray()) {
                const QJsonObject city = cv.toObject();
                const Place p{city.value(QLatin1String("id")).toString(), city.value(QLatin1String("lat")).toDouble(),
                              city.value(QLatin1String("lng")).toDouble()};
                if (std::fabs(p.lat) > 65) continue;
                (std::fabs(p.lat) >= 45 ? dense : fixtureOnly).push_back(p);
            }
        }
        QCOMPARE(int(dense.size() + fixtureOnly.size()), 73);
        // Phase 2 review F1 / critical-2A.md: real places 62-65 deg and the synthetic points of its sweep.
        const Place extra[] = {{QStringLiteral("kuopio"), 62.8924, 27.677},      {QStringLiteral("trondheim"), 63.4305, 10.3951},
                               {QStringLiteral("umea"), 63.8258, 20.263},        {QStringLiteral("arkhangelsk"), 64.5401, 40.5433},
                               {QStringLiteral("fairbanks"), 64.8378, -147.7164}, {QStringLiteral("torshavn"), 62.0079, -6.7909},
                               {QStringLiteral("p62.5N25E"), 62.5, 25},          {QStringLiteral("p64.5S100E"), -64.5, 100},
                               {QStringLiteral("p64S100E"), -64.0, 100},         {QStringLiteral("p65N0E"), 65.0, 0}};
        for (const Place& p : extra) dense.push_back(p);
        std::vector<common::CivilDate> fixtureDates;
        {
            const QJsonObject root = readJson(golden("prayer-Jafari.json.gz"), true).object();
            for (const QJsonValue& d : root.value(QLatin1String("dates")).toArray()) fixtureDates.push_back(*parseYmd(d.toString()));
        }
        QCOMPARE(int(fixtureDates.size()), 156);
        long computed = 0, unavailable = 0;
        const auto run = [&](const Place& p, const common::CivilDate& date) {
            for (const std::string& id : prayer::concreteMethodIds()) {
                for (const prayer::adhan::Madhab madhab : {prayer::adhan::Madhab::Shafi, prayer::adhan::Madhab::Hanafi}) {
                    prayer::DayRequest r;
                    r.latitude = p.lat;
                    r.longitude = p.lng;
                    r.date = date;
                    r.method = id;
                    r.madhab = madhab;
                    const auto got = prayer::calculateDay(r, *regions_);
                    if (got.ok()) {
                        ++computed;
                        continue;
                    }
                    if (++unavailable <= 20) {
                        qWarning("unavailable: %s %s %d-%02d-%02d %s: %s %s", qPrintable(p.id), id.c_str(), date.y, date.m, date.d,
                                 madhab == prayer::adhan::Madhab::Shafi ? "Shafi" : "Hanafi", got.error().code.c_str(),
                                 got.error().message.c_str());
                    }
                }
            }
        };
        for (const Place& p : fixtureOnly)
            for (const common::CivilDate& d : fixtureDates) run(p, d);
        long denseDays = 0;
        for (std::int64_t day = common::daysFromCivil({2026, 1, 1}); day <= common::daysFromCivil({2028, 12, 31}); ++day, ++denseDays)
            for (const Place& p : dense) run(p, common::civilFromDays(day));
        qInfo("noUnavailableDayAtOrBelow65: fixture-date places=%d dense places=%d dense days=%ld computed=%ld unavailable=%ld",
              int(fixtureOnly.size()), int(dense.size()), denseDays, computed, unavailable);
        QCOMPARE(denseDays, 1096L);
        QCOMPARE(unavailable, 0L);
        QCOMPARE(computed, 15L * 2 * (long(fixtureOnly.size()) * 156 + long(dense.size()) * 1096));
    }

    // ---- the guard never fires below the polar guard on the fixture dates (Shafi) -----------------------------------------------
    // Every layer-1 city with |lat| <= 65, every method, every date, through the service with the method's defaults: always computed.
    // For the methods whose default rounding is Nearest the six times equal the layer-1 Nearest row.
    void guardSilentElsewhere() {
        long checked = 0;
        for (const std::string& id : prayer::concreteMethodIds()) {
            const QJsonObject root = readJson(golden(("prayer-" + id + ".json.gz").c_str()), true).object();
            const QJsonArray dates = root.value(QLatin1String("dates")).toArray();
            for (const QJsonValue& cv : root.value(QLatin1String("cities")).toArray()) {
                const QJsonObject city = cv.toObject();
                if (std::fabs(city.value(QLatin1String("lat")).toDouble()) > 65) continue;
                const QJsonArray rows = city.value(QLatin1String("nearest")).toArray();
                for (int i = 0; i < dates.size(); ++i) {
                    prayer::DayRequest r;
                    r.latitude = city.value(QLatin1String("lat")).toDouble();
                    r.longitude = city.value(QLatin1String("lng")).toDouble();
                    r.date = *parseYmd(dates[i].toString());
                    r.method = id;
                    const auto got = prayer::calculateDay(r, *regions_);
                    QVERIFY2(got.ok(), qPrintable(QString::fromStdString(id) + QLatin1Char('/') + city.value(QLatin1String("id")).toString() +
                                                  QLatin1Char('/') + dates[i].toString()));
                    ++checked;
                    if (id == "Singapore") continue;  // service rounds up (Singapore's own rule); layer 1 has None/Nearest only
                    const QJsonArray row = rows[i].toArray();
                    QCOMPARE(isoOf(got.value().fajr), row[0].toString());
                    QCOMPARE(isoOf(got.value().asr), row[3].toString());
                    QCOMPARE(isoOf(got.value().maghrib), row[6].toString());
                    QCOMPARE(isoOf(got.value().isha), row[7].toString());
                }
            }
        }
        qInfo("guardSilentElsewhere: computed=%ld", checked);
        QCOMPARE(checked, 15L * 73 * 156);
    }

    // ---- layer 2: the old calculator ------------------------------------------------------------------------------------------
    void legacyCalc() { legacyFile("legacy-calc.json", 18 * (15 + 3) * 36 + 4 * 3); }
    void legacyMaghribDelay() { legacyFile("legacy-maghrib-delay.json", 5 * 4 * 4 * 24 + 61); }
    void legacyAdjustments() { legacyFile("legacy-adjustments.json", 5 * 4 * 3 * 10 * 2); }
    void legacyPolar() {
        legacyFile("legacy-polar.json", 17 * 4 * 3 + 8 + 4 + 1 + 1);
        // MoonsightingCommittee at 66 and 66.5 N on 2026-12-21: the old app showed asr before dhuhr; the guard makes them unavailable.
        QCOMPARE(guardHitsOnLegacySuccess_, 2L);
        QCOMPARE(autoTypeErrorResolved_, 1L);
        QCOMPARE(stringLatitudeNotExpressible_, 1L);
    }

    void legacyAutoRegion() {
        const QJsonObject root = readJson(golden("legacy-auto-region.json"), false).object();
        Tally t;
        for (const QJsonValue& v : root.value(QLatin1String("named")).toArray()) {
            const QJsonObject o = v.toObject();
            const double lat = o.value(QLatin1String("lat")).toDouble(), lng = o.value(QLatin1String("lng")).toDouble();
            const auto reg = regions_->detectRegion(lat, lng);
            t.check(reg ? QJsonValue(QString::fromStdString(reg->id)) : QJsonValue(QJsonValue::Null), o.value(QLatin1String("region")),
                    o.value(QLatin1String("id")).toString());
            t.check(QString::fromStdString(regions_->defaultMethodFor(lat, lng)), o.value(QLatin1String("defaultMethodFor")),
                    o.value(QLatin1String("id")).toString());
        }
        const QJsonArray grid = root.value(QLatin1String("grid")).toArray();
        for (const QJsonValue& v : grid) {
            const QJsonArray g = v.toArray();
            const double lat = g[0].toDouble(), lng = g[1].toDouble();
            const auto reg = regions_->detectRegion(lat, lng);
            const QString where = QStringLiteral("grid %1,%2").arg(lat).arg(lng);
            t.check(reg ? QJsonValue(QString::fromStdString(reg->id)) : QJsonValue(QJsonValue::Null), g[2], where);
            t.check(QString::fromStdString(regions_->defaultMethodFor(lat, lng)), g[3], where);
        }
        for (const QJsonValue& v : root.value(QLatin1String("autoCalc")).toArray()) {
            const QJsonObject o = v.toObject();
            prayer::DayRequest r;
            r.latitude = o.value(QLatin1String("lat")).toDouble();
            r.longitude = o.value(QLatin1String("lng")).toDouble();
            r.date = *parseYmd(o.value(QLatin1String("date")).toString());
            r.method = "Auto";
            const auto got = prayer::calculateDay(r, *regions_);
            const QString where = QStringLiteral("autoCalc ") + o.value(QLatin1String("city")).toString() + QLatin1Char(' ') +
                                  o.value(QLatin1String("date")).toString();
            QVERIFY2(got.ok(), qPrintable(where));
            t.check(QString::fromStdString(got.value().method), o.value(QLatin1String("resolvedMethod")), where);
            const QJsonObject want = o.value(QLatin1String("timesIso")).toObject();
            const common::UtcMs six[6] = {got.value().fajr, got.value().sunrise, got.value().dhuhr,
                                          got.value().asr, got.value().maghrib, got.value().isha};
            for (int i = 0; i < 6; ++i) t.check(isoOf(six[i]), want.value(QLatin1String(kSix[i])), where + QLatin1Char(' ') + kSix[i]);
            t.check(got.value().midnight ? QJsonValue(isoOf(*got.value().midnight)) : QJsonValue(QJsonValue::Undefined),
                    want.value(QLatin1String("midnight")), where + QStringLiteral(" midnight"));
        }
        qInfo("legacy-auto-region.json: grid=%d compared=%ld mismatches=%ld", int(grid.size()), t.compared, t.mismatches);
        legacyCompared_ += t.compared;
        legacyMismatches_ += t.mismatches;
        QCOMPARE(t.mismatches, 0L);
    }

    // The old "today" is the machine-local civil date of `now`. No zone database is used here: the fixture's own `todayDate`
    // (local midnight as a UTC instant) gives it. For every zone in this file (UTC-5 .. UTC+14) the UTC date of todayDate + 14 h is the
    // local date, because local midnight = local date 00:00 - offset and offset is in (-10 h, +14 h].
    void legacyNextPrayer() {
        const QJsonObject root = readJson(golden("legacy-next-prayer.json"), false).object();
        const QJsonArray cases = root.value(QLatin1String("cases")).toArray();
        QCOMPARE(cases.size(), 8 * 4 * 2 * 26);
        Tally t;
        long rolledOver = 0;
        for (int i = 0; i < cases.size(); ++i) {
            const QJsonObject c = cases[i].toObject();
            const QString where = QStringLiteral("next#%1 %2 %3 %4 delay=%5").arg(i).arg(c.value(QLatin1String("city")).toString(),
                c.value(QLatin1String("date")).toString(), c.value(QLatin1String("nowLabel")).toString()).arg(c.value(QLatin1String("maghribDelayMinutes")).toDouble());
            const auto todayMidnight = parseIso(c.value(QLatin1String("todayDate")).toString());
            const auto now = parseIso(c.value(QLatin1String("now")).toString());
            QVERIFY2(todayMidnight && now, qPrintable(where));
            const common::CivilDate today = common::utcFieldsFromUtcMs(common::plusMs(*todayMidnight, 14 * common::kMsPerHour)).date;
            prayer::DayRequest r;
            r.latitude = c.value(QLatin1String("lat")).toDouble();
            r.longitude = c.value(QLatin1String("lng")).toDouble();
            r.date = today;
            r.method = c.value(QLatin1String("method")).toString().toStdString();
            r.maghribDelayMinutes = c.value(QLatin1String("maghribDelayMinutes")).toDouble();

            // "today" as the old app computed it
            const auto day = prayer::calculateDay(r, *regions_);
            QVERIFY2(day.ok(), qPrintable(where));
            const QJsonObject want = c.value(QLatin1String("todayTimesIso")).toObject();
            const common::UtcMs six[6] = {day.value().fajr, day.value().sunrise, day.value().dhuhr,
                                          day.value().asr, day.value().maghrib, day.value().isha};
            for (int k = 0; k < 6; ++k) t.check(isoOf(six[k]), want.value(QLatin1String(kSix[k])), where + QLatin1Char(' ') + kSix[k]);
            t.check(day.value().midnight ? QJsonValue(isoOf(*day.value().midnight)) : QJsonValue(QJsonValue::Undefined),
                    want.value(QLatin1String("midnight")), where + QStringLiteral(" midnight"));

            const auto state = prayer::nextPrayer(r, *now, *regions_);
            QVERIFY2(state.ok() && state.value().available(), qPrintable(where));
            const common::Result<prayer::NextPrayer> next = *state.value().next;
            static const char* const names[] = {"fajr", "sunrise", "dhuhr", "maghrib", "midnight"};
            const QJsonObject wn = c.value(QLatin1String("next")).toObject();
            t.check(QString::fromLatin1(names[static_cast<int>(next.value().name)]), wn.value(QLatin1String("name")), where + QStringLiteral(" next.name"));
            t.check(isoOf(next.value().at), wn.value(QLatin1String("at")), where + QStringLiteral(" next.at"));
            t.check(next.value().nextDay ? QJsonValue(true) : QJsonValue(QJsonValue::Undefined), wn.value(QLatin1String("nextDay")),
                    where + QStringLiteral(" next.nextDay"));
            if (next.value().nextDay) ++rolledOver;
        }
        qInfo("legacy-next-prayer.json: cases=%d rolledOverToTomorrow=%ld compared=%ld mismatches=%ld", int(cases.size()), rolledOver,
              t.compared, t.mismatches);
        legacyCompared_ += t.compared;
        legacyMismatches_ += t.mismatches;
        QVERIFY(rolledOver > 0);
        QCOMPARE(t.mismatches, 0L);
    }

    void cleanupTestCase() {
        qInfo("layer2 total: compared=%ld mismatches=%ld | not compared: legacyDateField=%ld (machine-zone text), "
              "string-latitude cases=%ld (not expressible in the typed API) | deviations by design: Auto TypeError -> resolved=%ld, "
              "validity guard on a legacy success=%ld",
              legacyCompared_, legacyMismatches_, legacyDateFieldNotCompared_, stringLatitudeNotExpressible_, autoTypeErrorResolved_,
              guardHitsOnLegacySuccess_);
    }
};

QTEST_APPLESS_MAIN(PrayerGolden)
#include "prayer_test.moc"
