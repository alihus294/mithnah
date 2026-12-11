// Unit tests of core/prayer that the golden fixtures do not cover: JavaScript number/Date semantics, fdlibm vs adhan's Math use,
// qibla, method table vs content/data/methods.json, regions.json parsing (incl. negative cases), Rounding.Up, delay clamp, service
// error order, next-prayer rule. Expected doubles marked "Node" were produced by adhan 4.4.3 on Node 24.22.1 (bit patterns).
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "common/civil_date.h"
#include "prayer/adhan_port.h"
#include "prayer/astronomical.h"
#include "prayer/detail/js_math.h"
#include "prayer/methods.h"
#include "prayer/prayer_service.h"
#include "prayer/qibla.h"
#include "prayer/regions.h"

using namespace mithnah;
using namespace mithnah::prayer;

namespace {

double fromBits(std::uint64_t b) {
    double d;
    std::memcpy(&d, &b, sizeof d);
    return d;
}

/// QCOMPARE on doubles is fuzzy (qFuzzyCompare); exactness is checked on the bit pattern.
std::uint64_t bitsOf(double d) {
    std::uint64_t b;
    std::memcpy(&b, &d, sizeof b);
    return b;
}
#define QCOMPARE_EXACT(actual, expected) QCOMPARE(bitsOf(actual), bitsOf(expected))

const double kNaN = std::numeric_limits<double>::quiet_NaN();
const double kInf = std::numeric_limits<double>::infinity();

QByteArray readFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) qFatal("cannot open %s", qPrintable(path));
    return f.readAll();
}

RegionTable regionsOrDie() {
    auto t = RegionTable::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/regions.json")));
    if (!t.ok()) qFatal("regions.json: %s", t.error().message.c_str());
    return t.value();
}

common::UtcMs utc(int y, int m, int d, int h, int mi, int s, int ms = 0) {
    return common::utcMsFromUtcFields(common::CivilDateTime{common::CivilDate{y, m, d}, h, mi, s, ms});
}

}  // namespace

class PrayerUnits : public QObject {
    Q_OBJECT

private slots:
    void mathRoundIsJavaScriptRound() {
        QCOMPARE_EXACT(js::round(2.5), 3.0);
        QCOMPARE_EXACT(js::round(-2.5), -2.0);  // C round() would give -3
        QCOMPARE_EXACT(js::round(-0.5), -0.0);
        QCOMPARE_EXACT(js::round(0.49999999999999994), 0.0);  // floor(x + 0.5) would give 1
        QCOMPARE_EXACT(js::round(-7.5), -7.0);
        QVERIFY(std::isnan(js::round(kNaN)));
        QCOMPARE_EXACT(js::round(kInf), kInf);
        QCOMPARE_EXACT(js::sign(-3.0), -1.0);
        QCOMPARE_EXACT(js::sign(0.0), 0.0);
        QVERIFY(js::truthy(-1.0) && !js::truthy(0.0) && !js::truthy(-0.0) && !js::truthy(kNaN));
        QCOMPARE_EXACT(adhan::quadrantShiftAngle(-540.0), -180.0);  // -540 - 360*round(-1.5) = -540 + 360
        QCOMPARE_EXACT(adhan::quadrantShiftAngle(540.0), -180.0);   //  540 - 360*round(1.5)  =  540 - 720
    }

    void dateSemantics() {
        // Date.UTC(2026, 5, 21, -1, 0, 60): hours and seconds out of range are plain arithmetic.
        QCOMPARE_EXACT(js::dateUtc(2026, 5, 21, -1, 0, 60), double(utc(2026, 6, 20, 23, 1, 0).ms));
        QCOMPARE_EXACT(js::dateUtc(2026, 12, 1, 0, 0, 0), double(utc(2027, 1, 1, 0, 0, 0).ms));  // month 12 -> next January
        QVERIFY(std::isnan(js::dateUtc(2026, 0, 1, kNaN, 0, 0)));
        // new Date(t) truncates toward zero.
        QCOMPARE_EXACT(js::newDate(1234.9), 1234.0);
        QCOMPARE_EXACT(js::newDate(-1234.9), -1234.0);
        QVERIFY(std::isnan(js::newDate(8.64e15 + 1)));
        QCOMPARE_EXACT(js::getUtcSeconds(double(utc(2026, 1, 1, 0, 0, 59, 999).ms)), 59.0);
        QCOMPARE_EXACT(js::getUtcSeconds(-1.0), 59.0);  // 1969-12-31T23:59:59.999
        QVERIFY(std::isnan(js::getUtcSeconds(kNaN)));
    }

    void timeComponentsFloorChain() {
        // seconds = floor((num - (hours + minutes/60)) * 60 * 60), literally.
        const adhan::TimeComponents tc(10.5083333333333333);
        QCOMPARE_EXACT(tc.hours, 10.0);
        QCOMPARE_EXACT(tc.minutes, 30.0);
        QCOMPARE_EXACT(tc.seconds, 29.0);  // 10:30:30 minus a hair floors to :29, not :30
        // Node/adhan values where a reordered formula, floor((num - hours) * 3600 - minutes * 60), would give 3 and 4 instead.
        QCOMPARE_EXACT(adhan::TimeComponents(fromBits(0x3f4b4e81b4e81b4eULL)).seconds, 2.0);
        QCOMPARE_EXACT(adhan::TimeComponents(fromBits(0x3f56c16c16c16c16ULL)).seconds, 5.0);
        const adhan::TimeComponents neg(-0.25);
        QCOMPARE_EXACT(neg.hours, -1.0);
        QCOMPARE_EXACT(neg.minutes, 45.0);
    }

    void roundingModes() {
        const adhan::JsDate at00{double(utc(2026, 1, 1, 5, 0, 0).ms)};
        const adhan::JsDate at30{double(utc(2026, 1, 1, 5, 0, 30, 500).ms)};
        const adhan::JsDate at29{double(utc(2026, 1, 1, 5, 0, 29, 999).ms)};
        QCOMPARE_EXACT(adhan::roundedMinute(at00, adhan::Rounding::Up).t, double(utc(2026, 1, 1, 5, 1, 0).ms));  // Up adds a minute at :00
        QCOMPARE_EXACT(adhan::roundedMinute(at00, adhan::Rounding::Nearest).t, at00.t);
        QCOMPARE_EXACT(adhan::roundedMinute(at30, adhan::Rounding::Nearest).t, double(utc(2026, 1, 1, 5, 1, 0, 500).ms));  // ms kept
        QCOMPARE_EXACT(adhan::roundedMinute(at29, adhan::Rounding::Nearest).t, double(utc(2026, 1, 1, 5, 0, 0, 999).ms));
        QCOMPARE_EXACT(adhan::roundedMinute(at29, adhan::Rounding::None).t, at29.t);
        QVERIFY(!adhan::roundedMinute(adhan::JsDate{kNaN}, adhan::Rounding::Up).valid());
    }

    void singaporeRoundsUp() {
        const RegionTable regions = regionsOrDie();
        DayRequest r;
        r.latitude = 1.3521;
        r.longitude = 103.8198;
        r.date = common::CivilDate{2026, 6, 21};
        r.method = "Singapore";
        const auto up = calculateDay(r, regions);
        QVERIFY(up.ok());
        auto p = *methodParameters("Singapore");
        QCOMPARE(int(p.rounding), int(adhan::Rounding::Up));
        p.rounding = adhan::Rounding::None;
        const adhan::PrayerTimes raw(adhan::Coordinates{r.latitude, r.longitude}, r.date, p);
        // Up = the raw time's minute + 1, seconds zeroed
        const std::int64_t rawFajr = std::int64_t(raw.fajr.t);
        const std::int64_t expected = rawFajr - common::floorMod(rawFajr, 60000) + 60000;
        QCOMPARE(up.value().fajr.ms, expected);
    }

    void julianDay() {
        QCOMPARE_EXACT(adhan::astronomical::julianDay(2000, 1, 1.5), 2451545.0);   // J2000.0
        QCOMPARE_EXACT(adhan::astronomical::julianDay(1957, 10, 4.81), 2436116.31);  // Meeus example 7.a
        QCOMPARE(adhan::dayOfYear(common::CivilDate{2028, 12, 31}), 366);
        QCOMPARE(adhan::dayOfYear(common::CivilDate{2027, 3, 1}), 60);
    }

    // adhan calls Math.pow(T, 2) and Math.pow(T, 3). V8 evaluates them with the C library's pow; we use fdlibm. Measured on 401,194
    // calls: fdlibm and V8 differ by at most 1 ulp, only for the cube. Proof that this can never change a result in 1900..2100: every
    // sum that contains a cube is identical when the cube is moved one ulp down or up; and pow(T, 2) is exactly T*T.
    void powDifferencesAreAbsorbed() {
        long days = 0;
        // Every day the service accepts (Phase 3 ruling 3: 1900-01-01 .. 2200-12-31).
        for (std::int64_t day = common::daysFromCivil(kMinDate); day <= common::daysFromCivil(kMaxDate); ++day) {
            const common::CivilDate c = common::civilFromDays(day);
            for (double jd : {adhan::astronomical::julianDay(c.y, c.m, c.d) - 1, adhan::astronomical::julianDay(c.y, c.m, c.d),
                              adhan::astronomical::julianDay(c.y, c.m, c.d) + 1}) {
                const double T = adhan::astronomical::julianCentury(jd);
                QCOMPARE_EXACT(js::pow(T, 2), T * T);
                const double cube = js::pow(T, 3);
                for (double c3 : {std::nextafter(cube, -kInf), std::nextafter(cube, kInf)}) {
                    // Astronomical.js ascendingLunarNodeLongitude, meanObliquityOfTheEcliptic, meanSiderealTime with cube -> c3
                    const double omegaA = 125.04452 - 1934.136261 * T + 0.0020708 * js::pow(T, 2) + cube / 450000;
                    const double omegaB = 125.04452 - 1934.136261 * T + 0.0020708 * js::pow(T, 2) + c3 / 450000;
                    QCOMPARE_EXACT(adhan::unwindAngle(omegaB), adhan::unwindAngle(omegaA));
                    const double epsA = 23.439291 - 0.013004167 * T - 0.0000001639 * js::pow(T, 2) + 0.0000005036 * cube;
                    const double epsB = 23.439291 - 0.013004167 * T - 0.0000001639 * js::pow(T, 2) + 0.0000005036 * c3;
                    QCOMPARE_EXACT(epsB, epsA);
                    const double JD = T * 36525 + 2451545.0;
                    const double thA = 280.46061837 + 360.98564736629 * (JD - 2451545) + 0.000387933 * js::pow(T, 2) - cube / 38710000;
                    const double thB = 280.46061837 + 360.98564736629 * (JD - 2451545) + 0.000387933 * js::pow(T, 2) - c3 / 38710000;
                    QCOMPARE_EXACT(adhan::unwindAngle(thB), adhan::unwindAngle(thA));
                }
            }
            ++days;
        }
        QCOMPARE(days, 109938L);
    }

    // Arguments that adhan really passes (recorded from Node 24.22.1, see v8_math_probe/) where glibc's libm and V8 disagree in the
    // last bit. The vendored fdlibm must give V8's result: this fails if the trigonometry is ever routed to a platform libm.
    void fdlibmMatchesV8() {
        struct Case {
            int fn;  // 0 sin 1 cos 2 tan 3 asin 4 acos 5 atan 6 atan2(a, b)
            std::uint64_t a, b, v8;
        };
        const Case cases[] = {
            {0, 0x3feef59b34c6b5abULL, 0, 0x3fea59c731e5cef9ULL}, {0, 0x4017ab783f5e72e6ULL, 0, 0xbfd6e37edfc3cdb9ULL},
            {1, 0x4017ab783f5e72e6ULL, 0, 0x3fede23138d789ceULL}, {1, 0x4027aa85f836c710ULL, 0, 0x3fe7c6501fca5c1bULL},
            {2, 0x3fe62ab67bea8d1aULL, 0, 0x3fea8e9d60b32d78ULL}, {2, 0x3fd8f17a41df8865ULL, 0, 0x3fda49b7df2c4bd4ULL},
            {3, 0x3fe18b3a52f4a91eULL, 0, 0x3fe29187ea8d0f70ULL}, {3, 0x3fe28a1c11fa27c9ULL, 0, 0x3fe3c62e9b400220ULL},
            {4, 0x3fe40825fef1f9d5ULL, 0, 0x3fec9ed7a29df8b9ULL}, {4, 0xbfd7b68892b0943aULL, 0, 0x3fff34ad821b736eULL},
            {5, 0x3fdc06f2142ee624ULL, 0, 0x3fda6ac2f3e792c4ULL}, {5, 0x3fe7d967621f5d4aULL, 0, 0x3fe47ecdba8dca14ULL},
            {6, 0xbfd1bcf20204a342ULL, 0x3fee8148defebdf6ULL, 0xbfd21bb07e367b45ULL},
            {6, 0xbfcf898ae51c78c1ULL, 0x3feed316fa99771eULL, 0xbfd006be226e2798ULL},
        };
        for (const Case& c : cases) {
            const double a = fromBits(c.a), b = fromBits(c.b);
            double r = 0;
            switch (c.fn) {
            case 0: r = js::sin(a); break;
            case 1: r = js::cos(a); break;
            case 2: r = js::tan(a); break;
            case 3: r = js::asin(a); break;
            case 4: r = js::acos(a); break;
            case 5: r = js::atan(a); break;
            default: r = js::atan2(a, b); break;
            }
            QCOMPARE(bitsOf(r), c.v8);
        }
    }

    void qibla() {
        // Node: adhan.Qibla(new Coordinates(lat, lng)) bit patterns.
        QCOMPARE_EXACT(qiblaDirection(32.0256, 44.3269), fromBits(0x40693a247c01fa72ULL));
        QCOMPARE_EXACT(qiblaDirection(51.5074, -0.1278), fromBits(0x405dbf2e9885b09aULL));
        QCOMPARE_EXACT(qiblaDirection(-33.8688, 151.2093), fromBits(0x407157fe613c0462ULL));
        QCOMPARE_EXACT(qiblaDirection(21.3069, -157.8583), fromBits(0x40750e2ed200a1abULL));
        QCOMPARE_EXACT(qiblaDirection(21.3891, 39.8579), fromBits(0x4073e8b8e88b8ab2ULL));
        QCOMPARE_EXACT(qiblaDirection(69.6492, 18.9553), fromBits(0x406348f9e20d6b6aULL));
        QCOMPARE_EXACT(qiblaDirection(-90, 0), fromBits(0x4043e9c05341c674ULL));
        QCOMPARE_EXACT(qiblaDirection(-21.4225241, -140.1738182), fromBits(0x405c9893119e131cULL));
        QCOMPARE_EXACT(qiblaDirection(21.4225241, 39.8261818), fromBits(0x4066800000000000ULL));  // at the Kaaba: 180
    }

    // methods.cpp vs content/data/methods.json (the data file lacks adhan's method string and the rounding; see methods.h).
    void methodsMatchDataFile() {
        const QJsonObject root = QJsonDocument::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/methods.json"))).object();
        const QJsonArray methods = root.value(QLatin1String("methods")).toArray();
        QCOMPARE(methods.size(), 16);
        QCOMPARE(methods[0].toObject().value(QLatin1String("id")).toString(), QString::fromLatin1(kAutoMethodId));
        QVERIFY(methods[0].toObject().value(QLatin1String("params")).isNull());
        QCOMPARE(int(concreteMethodIds().size()), 15);
        for (int i = 1; i < methods.size(); ++i) {
            const QJsonObject m = methods[i].toObject();
            const std::string id = m.value(QLatin1String("id")).toString().toStdString();
            QCOMPARE(QString::fromStdString(concreteMethodIds()[std::size_t(i - 1)]), QString::fromStdString(id));
            QVERIFY(isValidMethodId(id));
            const auto p = methodParameters(id);
            QVERIFY(p.has_value());
            const QJsonObject j = m.value(QLatin1String("params")).toObject();
            QCOMPARE_EXACT(j.value(QLatin1String("fajrAngle")).toDouble(), p->fajrAngle);
            QCOMPARE_EXACT(j.value(QLatin1String("ishaAngle")).toDouble(), p->ishaAngle);
            QCOMPARE_EXACT(j.value(QLatin1String("maghribAngle")).toDouble(), p->maghribAngle);
            QCOMPARE_EXACT(j.value(QLatin1String("ishaInterval")).toDouble(), p->ishaInterval);
            QCOMPARE(j.value(QLatin1String("highLatitudeRule")).toString(), QStringLiteral("middleofthenight"));
            QCOMPARE(j.value(QLatin1String("polarCircleResolution")).toString(), QStringLiteral("Unresolved"));
            QCOMPARE(j.value(QLatin1String("shafaq")).toString(), QStringLiteral("general"));
            const QJsonObject a = j.value(QLatin1String("methodAdjustments")).toObject();
            QCOMPARE_EXACT(a.value(QLatin1String("fajr")).toDouble(), p->methodAdjustments.fajr);
            QCOMPARE_EXACT(a.value(QLatin1String("sunrise")).toDouble(), p->methodAdjustments.sunrise);
            QCOMPARE_EXACT(a.value(QLatin1String("dhuhr")).toDouble(), p->methodAdjustments.dhuhr);
            QCOMPARE_EXACT(a.value(QLatin1String("asr")).toDouble(), p->methodAdjustments.asr);
            QCOMPARE_EXACT(a.value(QLatin1String("maghrib")).toDouble(), p->methodAdjustments.maghrib);
            QCOMPARE_EXACT(a.value(QLatin1String("isha")).toDouble(), p->methodAdjustments.isha);
            QCOMPARE(int(p->rounding), int(id == "Singapore" ? adhan::Rounding::Up : adhan::Rounding::Nearest));
        }
        QCOMPARE(QString::fromStdString(methodParameters("JafariWide")->method), QStringLiteral("Jafari"));
        QVERIFY(!isValidMethodId("jafari") && !isValidMethodId("") && !isValidMethodId("Foo"));
        QVERIFY(!methodParameters("Auto").has_value());
    }

    void regionsParseNegative() {
        const QByteArray good = readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/regions.json"));
        QVERIFY(RegionTable::fromJson(good).ok());
        QCOMPARE(int(regionsOrDie().regions().size()), 9);
        QCOMPARE(QString::fromStdString(regionsOrDie().regions().front().id), QStringLiteral("bahrain"));
        QCOMPARE(QString::fromStdString(regionsOrDie().fallbackMethod()), QStringLiteral("Jafari"));

        const auto code = [](const QByteArray& json) {
            const auto r = RegionTable::fromJson(json);
            return r.ok() ? QStringLiteral("ok") : QString::fromStdString(r.error().code);
        };
        QCOMPARE(code(""), QStringLiteral("regions.json"));
        QCOMPARE(code("[1,2]"), QStringLiteral("regions.json"));
        QCOMPARE(code("{\"schema\":\"x\"}"), QStringLiteral("regions.schema"));
        const QByteArray head = "{\"schema\":\"mithnah-data-regions/1\",";
        const QByteArray fb = ",\"fallback\":{\"method\":\"Jafari\"}}";
        const QByteArray box = "\"latMin\":1,\"latMax\":2,\"lngMin\":1,\"lngMax\":2";
        QCOMPARE(code(head + "\"regions\":[],\"priority\":[]" + fb), QStringLiteral("ok"));
        QCOMPARE(code(head + "\"regions\":{},\"priority\":[]" + fb), QStringLiteral("regions.regions"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Foo\",\"fiqh\":\"s\"," + box + "}],\"priority\":[\"a\"]" + fb),
                 QStringLiteral("regions.method"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Auto\",\"fiqh\":\"s\"," + box + "}],\"priority\":[\"a\"]" + fb),
                 QStringLiteral("regions.method"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Jafari\",\"fiqh\":\"s\",\"latMin\":\"1\",\"latMax\":2,\"lngMin\":1,"
                             "\"lngMax\":2}],\"priority\":[\"a\"]" + fb),
                 QStringLiteral("regions.box"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Jafari\",\"fiqh\":\"s\",\"latMin\":3,\"latMax\":2,\"lngMin\":1,"
                             "\"lngMax\":2}],\"priority\":[\"a\"]" + fb),
                 QStringLiteral("regions.box"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Jafari\",\"fiqh\":\"s\"," + box + "}],\"priority\":[\"b\"]" + fb),
                 QStringLiteral("regions.priority"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Jafari\",\"fiqh\":\"s\"," + box + "}],\"priority\":[\"a\",\"a\"]" + fb),
                 QStringLiteral("regions.priority"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Jafari\",\"fiqh\":\"s\"," + box + "}],\"priority\":[]" + fb),
                 QStringLiteral("regions.priority"));
        QCOMPARE(code(head + "\"regions\":[{\"id\":\"a\",\"method\":\"Jafari\",\"fiqh\":\"s\"," + box + "},{\"id\":\"a\",\"method\":"
                             "\"Jafari\",\"fiqh\":\"s\"," + box + "}],\"priority\":[\"a\"]" + fb),
                 QStringLiteral("regions.regions"));
        QCOMPARE(code(head + "\"regions\":[],\"priority\":[]}"), QStringLiteral("regions.fallback"));
        QCOMPARE(code(head + "\"regions\":[],\"priority\":[],\"fallback\":{\"method\":\"Auto\"}}"), QStringLiteral("regions.fallback"));

        const RegionTable t = regionsOrDie();
        QVERIFY(!t.detectRegion(kNaN, 44).has_value());
        QCOMPARE(QString::fromStdString(t.defaultMethodFor(kNaN, kNaN)), QStringLiteral("Jafari"));
    }

    void maghribDelayClamp() {
        QCOMPARE(clampMaghribDelayMinutes(kNaN), 0);
        QCOMPARE(clampMaghribDelayMinutes(kInf), 0);
        QCOMPARE(clampMaghribDelayMinutes(-5), 0);
        QCOMPARE(clampMaghribDelayMinutes(2.5), 3);
        QCOMPARE(clampMaghribDelayMinutes(-0.5), 0);
        QCOMPARE(clampMaghribDelayMinutes(59.4), 59);
        QCOMPARE(clampMaghribDelayMinutes(61), 60);
        QCOMPARE(clampMaghribDelayMinutes(90), 60);
    }

    void serviceErrorOrder() {
        const RegionTable regions = regionsOrDie();
        DayRequest r;
        r.date = common::CivilDate{2026, 6, 21};
        const auto codeOf = [&](double lat, double lng, const char* method, common::CivilDate date) {
            DayRequest q = r;
            q.latitude = lat;
            q.longitude = lng;
            q.method = method;
            q.date = date;
            const auto res = calculateDay(q, regions);
            return res.ok() ? std::string("ok") : res.error().code;
        };
        const common::CivilDate d = r.date;
        QCOMPARE(codeOf(kNaN, 44, "Jafari", d), std::string(errors::kBadLocation));
        QCOMPARE(codeOf(kInf, 44, "Jafari", d), std::string(errors::kBadLocation));
        QCOMPARE(codeOf(32, 180.0001, "Jafari", d), std::string(errors::kBadLocation));
        QCOMPARE(codeOf(32, 180, "Jafari", d), std::string("ok"));
        QCOMPARE(codeOf(70, 18, "Foo", d), std::string(errors::kPolarLatitude));  // polar guard before the method check, as before
        QCOMPARE(codeOf(70, 18, "Auto", d), std::string(errors::kPolarLatitude));  // Auto -> fallback Jafari -> polar
        QCOMPARE(codeOf(65, 18.9553, "Jafari", common::CivilDate{2026, 3, 20}), std::string("ok"));  // exactly 65 passes
        QCOMPARE(codeOf(32, 44, "Foo", d), std::string(errors::kBadMethod));
        QCOMPARE(codeOf(32, 44, "Jafari", common::CivilDate{2026, 2, 30}), std::string(errors::kBadDate));
        DayRequest bad = r;
        bad.latitude = 32;
        bad.longitude = 44;
        bad.method = "Jafari";
        const auto e = calculateDay(DayRequest{bad.latitude, 200, d, "Jafari", adhan::Madhab::Shafi, {}, 0}, regions);
        QVERIFY(!e.ok() && !isUnavailableAtLocation(e.error()));
        const auto polar = calculateDay(DayRequest{80, 0, d, "Jafari", adhan::Madhab::Shafi, {}, 0}, regions);
        QVERIFY(!polar.ok() && isUnavailableAtLocation(polar.error()));
    }

    void userAdjustmentsDoNotTripTheGuard() {
        // fajr +60 / sunrise -60 put fajr after sunrise; the guard looks at the method's own times, so this is still a valid day
        // (the old app showed it the same way; pinned by legacy-adjustments.json).
        const RegionTable regions = regionsOrDie();
        DayRequest r{32.0256, 44.3269, common::CivilDate{2026, 6, 21}, "Jafari", adhan::Madhab::Shafi, {}, 0};
        r.adjustments.fajr = 60;
        r.adjustments.sunrise = -60;
        const auto got = calculateDay(r, regions);
        QVERIFY(got.ok());
        QVERIFY(got.value().fajr > got.value().sunrise);
    }

    void nextPrayerRule() {
        PrayerDay day;
        day.fajr = utc(2026, 6, 21, 0, 30, 0);
        day.sunrise = utc(2026, 6, 21, 2, 0, 0);
        day.dhuhr = utc(2026, 6, 21, 9, 0, 0);
        day.asr = utc(2026, 6, 21, 12, 45, 0);
        day.maghrib = utc(2026, 6, 21, 16, 30, 0);
        day.isha = utc(2026, 6, 21, 17, 30, 0);
        auto n = nextPrayerWithinDay(day, day.fajr);  // now == fajr -> fajr (>=)
        QVERIFY(n && n->name == NextPrayerName::Fajr && !n->nextDay);
        n = nextPrayerWithinDay(day, common::plusMs(day.dhuhr, 1));  // asr is never a "next" cell
        QVERIFY(n && n->name == NextPrayerName::Maghrib);
        n = nextPrayerWithinDay(day, common::plusMs(day.maghrib, 1));  // no midnight -> nothing left today
        QVERIFY(!n);
        day.midnight = utc(2026, 6, 21, 20, 30, 0);
        n = nextPrayerWithinDay(day, common::plusMs(day.maghrib, 1));
        QVERIFY(n && n->name == NextPrayerName::Midnight && n->at == *day.midnight);
    }

    // ---- Phase 3 rulings 1-4 -------------------------------------------------------------------------------------------------

    // Ruling 1 (Phase 2 review F1): the guard compares UNROUNDED instants, non-strictly, and flags only a missing value, asr before
    // dhuhr or asr after sunset. These days are in order before rounding (maghrib a few seconds before isha, both rounding to the
    // same minute) and the old app showed them; the strict guard on rounded times called them "unavailable".
    void guardUsesUnroundedNonStrictOrder() {
        const RegionTable regions = regionsOrDie();
        struct Case {
            const char* where;
            double lat, lng;
            common::CivilDate date;
            const char* method;
        };
        const Case cases[] = {
            {"62.5N 25E", 62.5, 25, {2026, 6, 13}, "QatifShia"},
            {"Kuopio", 62.8924, 27.677, {2028, 7, 3}, "QatifShia"},
            {"Trondheim", 63.4305, 10.3951, {2028, 7, 8}, "QatifShia"},
            {"Umea", 63.8258, 20.263, {2026, 5, 30}, "QatifShia"},
            {"Arkhangelsk", 64.5401, 40.5433, {2026, 7, 16}, "QatifShia"},
            {"Arkhangelsk", 64.5401, 40.5433, {2028, 5, 25}, "QatifShia"},
            {"64.5S 100E", -64.5, 100, {2026, 11, 29}, "Jafari"},
            {"64S 100E", -64.0, 100, {2026, 11, 29}, "Tehran"},
        };
        for (const Case& c : cases) {
            for (const adhan::Madhab madhab : {adhan::Madhab::Shafi, adhan::Madhab::Hanafi}) {
                const auto got = calculateDay(DayRequest{c.lat, c.lng, c.date, c.method, madhab, {}, 0}, regions);
                QVERIFY2(got.ok(), qPrintable(QString::fromLatin1(c.where) + QLatin1Char(' ') + QString::fromStdString(got.ok() ? "" : got.error().message)));
            }
        }
    }

    // Ruling 1, "fallback fajr/isha are valid": adhan's high-latitude isha may come before maghrib (or before sunset) in late summer
    // at 62-65 deg. The old strict guard flagged these; the ruled guard does not, so the wall shows adhan's times as the old app did.
    // Pinned on purpose (consequence reported to the director): isha before maghrib is shown, not hidden.
    void fallbackIshaBeforeMaghribIsShown() {
        const RegionTable regions = regionsOrDie();
        const auto fairbanks = calculateDay(DayRequest{64.8378, -147.7164, {2028, 9, 1}, "MuslimWorldLeague", adhan::Madhab::Shafi, {}, 0}, regions);
        QVERIFY(fairbanks.ok());
        QVERIFY(fairbanks.value().isha < fairbanks.value().maghrib);
        const auto torshavn = calculateDay(DayRequest{62.0079, -6.7909, {2028, 8, 18}, "NorthAmerica", adhan::Madhab::Shafi, {}, 0}, regions);
        QVERIFY(torshavn.ok());  // the Phase 2 review's other "guard is right" case; computes (adhan 4.4.3 on Node: isha after maghrib here)
    }

    // Ruling 1: what is still flagged. MoonsightingCommittee (the only method past the polar guard) at 66 N on 2026-12-21: adhan's
    // asr falls before dhuhr (legacy-polar.json); deep polar night: an Invalid Date.
    void guardStillFlagsGarbage() {
        const RegionTable regions = regionsOrDie();
        bool sawOutOfOrder = false, sawInvalid = false;
        for (int day = 1; day <= 31; ++day) {
            const auto got = calculateDay(DayRequest{69.6492, 18.9553, {2026, 12, day}, "MoonsightingCommittee", adhan::Madhab::Shafi, {}, 0}, regions);
            if (got.ok()) continue;
            QVERIFY(isUnavailableAtLocation(got.error()));
            sawOutOfOrder = sawOutOfOrder || got.error().code == errors::kOutOfOrder;
            sawInvalid = sawInvalid || got.error().code == errors::kInvalidResult;
        }
        QVERIFY(sawInvalid);
        const auto at66 = calculateDay(DayRequest{66, 25, {2026, 12, 21}, "MoonsightingCommittee", adhan::Madhab::Shafi, {}, 0}, regions);
        const auto at66b = calculateDay(DayRequest{66.5, 25, {2026, 12, 21}, "MoonsightingCommittee", adhan::Madhab::Shafi, {}, 0}, regions);
        sawOutOfOrder = sawOutOfOrder || (!at66.ok() && at66.error().code == errors::kOutOfOrder) ||
                        (!at66b.ok() && at66b.error().code == errors::kOutOfOrder);
        QVERIFY(sawOutOfOrder);
    }

    // Ruling 3: only 1900-01-01 .. 2200-12-31. Years 0..99 (which JavaScript's Date.UTC maps to 1900..1999, review N1) never reach
    // the port.
    void dateRangeIsEnforced() {
        const RegionTable regions = regionsOrDie();
        const auto codeOf = [&](common::CivilDate d) {
            const auto r = calculateDay(DayRequest{33.3152, 44.3661, d, "Jafari", adhan::Madhab::Shafi, {}, 0}, regions);
            return r.ok() ? std::string("ok") : r.error().code;
        };
        QCOMPARE(codeOf({1899, 12, 31}), std::string(errors::kBadDate));
        QCOMPARE(codeOf({1900, 1, 1}), std::string("ok"));
        QCOMPARE(codeOf({2200, 12, 31}), std::string("ok"));
        QCOMPARE(codeOf({2201, 1, 1}), std::string(errors::kBadDate));
        QCOMPARE(codeOf({50, 6, 15}), std::string(errors::kBadDate));
        QCOMPARE(codeOf({99, 12, 31}), std::string(errors::kBadDate));
        QCOMPARE(codeOf({1, 1, 1}), std::string(errors::kBadDate));
        QVERIFY(!isUnavailableAtLocation(common::Error{errors::kBadDate, ""}));
    }

    // Ruling 2: "unavailable" is a state of nextPrayer, never an error. Today's remaining prayers come first whatever tomorrow holds.
    void nextPrayerUnavailableIsAState() {
        const RegionTable regions = regionsOrDie();
        // Tromso, MoonsightingCommittee: find a day that computes while the next day does not (the edge of the polar night).
        DayRequest r{69.6492, 18.9553, {2026, 1, 1}, "MoonsightingCommittee", adhan::Madhab::Shafi, {}, 0};
        bool found = false;
        for (int k = 0; k < 366 && !found; ++k) {
            r.date = common::addDays(common::CivilDate{2026, 1, 1}, k);
            DayRequest t = r;
            t.date = common::addDays(r.date, 1);
            const auto today = calculateDay(r, regions);
            const auto tomorrow = calculateDay(t, regions);
            found = today.ok() && !tomorrow.ok() && isUnavailableAtLocation(tomorrow.error());
            if (!found) continue;
            const PrayerDay& d = today.value();
            // before fajr: today's fajr, tomorrow not even looked at
            auto n = nextPrayer(r, common::plusMs(d.fajr, -1), regions);
            QVERIFY(n.ok() && n.value().available());
            QCOMPARE(int(n.value().next->name), int(NextPrayerName::Fajr));
            QVERIFY(n.value().next->at == d.fajr && !n.value().next->nextDay);
            // after the day's last cell: the unavailable state with tomorrow's reason, not an error
            const common::UtcMs last = d.midnight ? *d.midnight : d.maghrib;
            n = nextPrayer(r, common::plusMs(last, 1), regions);
            QVERIFY2(n.ok(), "unavailable tomorrow must not be an error");
            QVERIFY(!n.value().available());
            QCOMPARE(n.value().unavailableCode, tomorrow.error().code);
        }
        QVERIFY2(found, "no Tromso day with an unavailable tomorrow in 2026: the test would be vacuous");

        // today itself unavailable (polar guard): a state too
        const auto polar = nextPrayer(DayRequest{70, 18, {2026, 6, 21}, "Jafari", adhan::Madhab::Shafi, {}, 0}, common::UtcMs{0}, regions);
        QVERIFY(polar.ok() && !polar.value().available());
        QCOMPARE(polar.value().unavailableCode, std::string(errors::kPolarLatitude));
        // bad input stays an error
        const auto badMethod = nextPrayer(DayRequest{33, 44, {2026, 6, 21}, "Foo", adhan::Madhab::Shafi, {}, 0}, common::UtcMs{0}, regions);
        QVERIFY(!badMethod.ok());
        QCOMPARE(badMethod.error().code, std::string(errors::kBadMethod));
        // the last supported day: tomorrow is past kMaxDate -> unavailable, not an error
        const DayRequest last{33.3152, 44.3661, kMaxDate, "Jafari", adhan::Madhab::Shafi, {}, 0};
        const auto lastDay = calculateDay(last, regions);
        QVERIFY(lastDay.ok() && lastDay.value().midnight.has_value());
        const auto end = nextPrayer(last, common::plusMs(*lastDay.value().midnight, 1), regions);
        QVERIFY(end.ok() && !end.value().available());
        QCOMPARE(end.value().unavailableCode, std::string(errors::kBadDate));
        // an ordinary day rolls over to tomorrow's fajr
        const DayRequest baghdad{33.3152, 44.3661, {2026, 6, 21}, "Jafari", adhan::Madhab::Shafi, {}, 0};
        const auto bd = calculateDay(baghdad, regions);
        const auto roll = nextPrayer(baghdad, common::plusMs(*bd.value().midnight, 1), regions);
        QVERIFY(roll.ok() && roll.value().available() && roll.value().next->nextDay);
    }

    // Ruling 4: core/prayer calls no platform libm function. js::floor/ceil/trunc/abs go to the vendored fdlibm and JavaScript's
    // `%` is jsRemainder; both must equal the exact IEEE results (compared here with the C library, which the test may use).
    void jsMathMatchesIeee() {
        const double inf = std::numeric_limits<double>::infinity();
        const double vals[] = {0.0, -0.0, 0.5, -0.5, 1.0, -1.0, 1.5, -1.5, 2.5, -2.5, 1e300, -1e300, 4.9e-324, -4.9e-324, 2251799813685247.5,
                               -2251799813685247.5, 4503599627370497.0, 123456.789, -98765.4321, 2026.0, 1900.0, 2200.0, inf, -inf};
        for (const double x : vals) {
            QCOMPARE(bitsOf(js::floor(x)), bitsOf(std::floor(x)));
            QCOMPARE(bitsOf(js::ceil(x)), bitsOf(std::ceil(x)));
            QCOMPARE(bitsOf(js::trunc(x)), bitsOf(std::trunc(x)));
            QCOMPARE(bitsOf(js::abs(x)), bitsOf(std::fabs(x)));
        }
        QVERIFY(js::isNaN(js::floor(kNaN)) && js::isNaN(js::ceil(kNaN)) && js::isNaN(js::trunc(kNaN)));
        // jsRemainder == fmod, bit for bit: special values, the leap-year uses, and 200,000 random pairs over the whole exponent range
        for (const double n : vals) {
            for (const double d : vals) {
                const double want = std::fmod(n, d);
                const double got = js::jsRemainder(n, d);
                if (std::isnan(want)) {
                    QVERIFY(js::isNaN(got));
                } else {
                    QCOMPARE(bitsOf(got), bitsOf(want));
                }
            }
        }
        for (int y = 1900; y <= 2200; ++y) {
            for (const double d : {4.0, 100.0, 400.0}) QCOMPARE(bitsOf(js::jsRemainder(y, d)), bitsOf(std::fmod(double(y), d)));
        }
        std::uint64_t state = 0x9E3779B97F4A7C15ULL;
        const auto next = [&] {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            return state;
        };
        for (int i = 0; i < 200000; ++i) {
            const double n = fromBits(next() & 0xFFEFFFFFFFFFFFFFULL);  // clears one exponent bit: never inf/NaN
            const double d = fromBits(next() & 0xFFEFFFFFFFFFFFFFULL);
            const double want = std::fmod(n, d);
            const double got = js::jsRemainder(n, d);
            if (std::isnan(want)) {
                QVERIFY(js::isNaN(got));
            } else if (bitsOf(got) != bitsOf(want)) {
                QFAIL(qPrintable(QStringLiteral("jsRemainder(%1, %2)").arg(n, 0, 'g', 17).arg(d, 0, 'g', 17)));
            }
        }
    }

    void polarResolutionStrategies() {
        // Not used by any shipped method (all are Unresolved), ported for completeness. Expected: Node, adhan 4.4.3, MuslimWorldLeague
        // at Tromso on 2026-12-21 (polar night), columns fajr sunrise dhuhr asr sunset maghrib isha.
        auto p = *methodParameters("MuslimWorldLeague");
        const adhan::Coordinates tromso{69.6492, 18.9553};
        const common::CivilDate dec{2026, 12, 21};
        const adhan::PrayerTimes unresolved(tromso, dec, p);
        QVERIFY(!unresolved.sunrise.valid());
        const auto row = [](const adhan::PrayerTimes& t) {
            QStringList out;
            for (adhan::JsDate d : {t.fajr, t.sunrise, t.dhuhr, t.asr, t.sunset, t.maghrib, t.isha}) {
                if (!d.valid()) {
                    out << QStringLiteral("null");
                    continue;
                }
                const common::CivilDateTime f = common::utcFieldsFromUtcMs(*d.utc());
                out << QString::asprintf("%02d:%02d:%02d.%03d", f.hour, f.minute, f.second, f.millisecond);
            }
            return out.join(QLatin1Char(' '));
        };
        p.polarCircleResolution = adhan::PolarCircleResolution::AqrabBalad;
        const adhan::PrayerTimes balad(tromso, dec, p);
        QCOMPARE(row(balad), QStringLiteral("05:19:00.000 10:07:00.000 10:43:00.000 10:47:00.000 11:18:00.000 11:18:00.000 15:54:00.000"));
        p.polarCircleResolution = adhan::PolarCircleResolution::AqrabYaum;
        const adhan::PrayerTimes yaum(tromso, dec, p);
        QCOMPARE(row(yaum), QStringLiteral("04:50:00.000 09:57:00.000 10:32:00.000 09:52:00.000 11:06:00.000 11:06:00.000 16:00:00.000"));
        QCOMPARE(common::utcFieldsFromUtcMs(*yaum.fajr.utc()).date, dec);
        QCOMPARE(int(adhan::recommendedHighLatitudeRule(tromso)), int(adhan::HighLatitudeRule::SeventhOfTheNight));
        QCOMPARE(int(yaum.nextPrayer(yaum.fajr.t)), int(adhan::Prayer::Sunrise));
        QCOMPARE(int(yaum.currentPrayer(yaum.isha.t)), int(adhan::Prayer::Isha));
        QCOMPARE(int(yaum.nextPrayer(js::kNaN)), int(adhan::Prayer::Fajr));  // NaN compares false, like a JS Invalid Date
    }
};

QTEST_APPLESS_MAIN(PrayerUnits)
#include "test_prayer_units.moc"
