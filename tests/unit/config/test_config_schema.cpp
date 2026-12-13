// Work order 3A: schema v3 rules, the lenient file parser, the strict mutation validator, the storage verdict, and property tests
// (seeded, mutation-based: start from a valid config and damage it at random; every result must be a valid config or a defined
// verdict, and round-trip exactly).
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>

#include <cmath>
#include <limits>

#include "config/diff.h"
#include "config/schema.h"

using namespace mithnah;
using namespace mithnah::config;

namespace {

QJsonObject defaultsJson() { return configToJson(defaultConfig()); }

ParseOutcome parseWith(const QString& key, const QJsonValue& v) {
    QJsonObject j = defaultsJson();
    j.insert(key, v);
    return parseConfig(j);
}

ParseOutcome parseWithin(const QString& parent, const QString& key, const QJsonValue& v) {
    QJsonObject j = defaultsJson();
    QJsonObject sub = j.value(parent).toObject();
    sub.insert(key, v);
    j.insert(parent, sub);
    return parseConfig(j);
}

// --- random JSON for the property tests ---------------------------------------------------------------------------------------
QString randomString(QRandomGenerator& r) {
    static const char32_t pool[] = {U'a', U'Z', U'5', U' ', U'\t', U'\n', 0x0627, 0x0644, 0x064B, 0x200B, 0x200C, 0x202E,
                                    0x3164, 0xFFFF, 0xE000, 0x1F600, 0x0000, U'"', U'\\', 0x00A0, 0x2028, U'-', U'/'};
    const int n = r.bounded(0, r.bounded(2) ? 8 : 300);
    QString s;
    for (int i = 0; i < n; ++i) {
        const int pick = r.bounded(int(std::size(pool)) + 2);
        if (pick == int(std::size(pool))) {
            s.append(QChar(ushort(0xD800 + r.bounded(0x400))));  // lone high surrogate
        } else if (pick == int(std::size(pool)) + 1) {
            s.append(QChar(ushort(0xDC00 + r.bounded(0x400))));  // lone low surrogate
        } else {
            const char32_t cp = pool[pick];
            s.append(QString::fromUcs4(&cp, 1));
        }
    }
    return s;
}

QJsonValue randomValue(QRandomGenerator& r, int depth = 0) {
    static const double numbers[] = {0,    -0.0, 1,     -1,    2,    3,    3.5,  4,     12,  24,   59.999, 60,   61,  -60, -61,
                                     90,   90.0000001, -90.5, 180, 181,  1e9,  -1e9, 1e99, -1e99, 1e308, 4294967296.0,
                                     2147483648.0, -2147483649.0, 1356, 1500, 1501, 3600, 3601, 0.5, 1e-300};
    switch (r.bounded(depth > 2 ? 5 : 7)) {
        case 0: return QJsonValue(QJsonValue::Null);
        case 1: return QJsonValue(r.bounded(2) == 1);
        case 2: return QJsonValue(numbers[r.bounded(int(std::size(numbers)))]);
        case 3: return QJsonValue(r.generateDouble() * 400.0 - 200.0);
        case 4: return QJsonValue(randomString(r));
        case 5: {
            QJsonArray a;
            const int n = r.bounded(r.bounded(4) == 0 ? 60 : 4);
            for (int i = 0; i < n; ++i) a.append(randomValue(r, depth + 1));
            return a;
        }
        default: {
            QJsonObject o;
            static const char* keys[] = {"lat", "lng", "name", "year", "month", "deltaDays", "fajr", "isha", "kioskLock", "x"};
            const int n = r.bounded(5);
            for (int i = 0; i < n; ++i) o.insert(QString::fromLatin1(keys[r.bounded(int(std::size(keys)))]), randomValue(r, depth + 1));
            return o;
        }
    }
}

/// Damages a valid config object at 1..4 random places (top-level and nested), including removals and unknown keys.
QJsonObject mutated(QRandomGenerator& r, QJsonObject j) {
    const QStringList top = j.keys();
    const int n = r.bounded(1, 5);
    for (int i = 0; i < n; ++i) {
        const QString k = top.at(r.bounded(top.size()));
        const int what = r.bounded(5);
        if (what == 0) {
            j.remove(k);
        } else if (what == 1 && j.value(k).isObject()) {
            QJsonObject sub = j.value(k).toObject();
            const QStringList subKeys = sub.keys();
            if (!subKeys.isEmpty()) sub.insert(subKeys.at(r.bounded(subKeys.size())), randomValue(r));
            j.insert(k, sub);
        } else if (what == 2) {
            j.insert(QStringLiteral("unknown") + QString::number(r.bounded(3)), randomValue(r));
        } else {
            j.insert(k, randomValue(r));
        }
    }
    return j;
}

/// A random VALID config built through the strict path (so the round-trip covers non-default values).
Config randomValidConfig(QRandomGenerator& r) {
    Config c = defaultConfig();
    c.location.lat = r.generateDouble() * 180.0 - 90.0;
    c.location.lng = r.generateDouble() * 360.0 - 180.0;
    c.location.name = r.bounded(2) ? QStringLiteral("كربلاء") : QString();
    c.zone = r.bounded(2) ? QStringLiteral("America/Argentina/Buenos_Aires") : QStringLiteral("Asia/Bahrain");
    c.method = r.bounded(2) ? QStringLiteral("Auto") : QStringLiteral("Tehran");
    c.madhab = r.bounded(2) ? QStringLiteral("Hanafi") : QStringLiteral("Shafi");
    c.marja = r.bounded(2) ? std::optional<QString>(QStringLiteral("sistani")) : std::nullopt;
    c.onboardingCompleted = r.bounded(2) == 1;
    c.locationAccuracyMeters = r.bounded(2) ? std::optional<int>(r.bounded(kMaxLocationAccuracyMeters + 1)) : std::nullopt;
    c.locationSource = r.bounded(2) ? std::optional<QString>(locationSources().at(r.bounded(locationSources().size()))) : std::nullopt;
    c.locationFixedAt = r.bounded(2) ? std::optional<QString>(QStringLiteral("2026-12-12T10:00:00Z")) : std::nullopt;
    c.calendar = r.bounded(2) ? QStringLiteral("umm-al-qura") : QStringLiteral("islamic-civil");
    if (r.bounded(2)) c.hijriCorrection = HijriCorrection{r.bounded(1356, 1501), r.bounded(1, 13), r.bounded(2) ? 1 : -1};
    c.maghribDelayMinutes = r.bounded(61);
    c.mosqueName = QStringLiteral("حسينية الرسول الأعظم");
    c.hideAsr = r.bounded(2) == 1;
    c.occasionOverride = QStringLiteral("eid");
    c.clockFormat = QStringLiteral("24");
    for (int& a : c.adjustmentsMinutes) a = r.bounded(-60, 61);
    c.announcementText = r.bounded(2) ? QStringLiteral("صلاة الجماعة الساعة ٨") : QString();
    c.announcementAutoHideSeconds = r.bounded(3601);
    c.imamList = QStringList{QStringLiteral("الشيخ علي"), QStringLiteral("Sayed Hasan")};
    c.imamName = c.imamList.first();
    c.textSize = textSizes().at(r.bounded(textSizes().size()));
    c.features.kioskLock = r.bounded(2) == 1;
    c.features.qiblaDisplay = r.bounded(2) == 1;
    return c;
}

}  // namespace

class TestConfigSchema : public QObject {
    Q_OBJECT
private slots:
    void defaultsAreValidAndRoundTrip() {
        const Config d = defaultConfig();
        QCOMPARE(validateConfig(d), QStringList());
        const ParseOutcome p = parseConfig(configToJson(d));
        QCOMPARE(p.issues, QStringList());
        QVERIFY(p.config == d);
        // The place, zone, method and calendar are the build's region (rulings 180-181; test_config_profiles checks the profiles).
        QCOMPARE(d.zone, buildRegion().zone);
        QCOMPARE(d.method, buildRegion().method);
        QCOMPARE(d.calendar, buildRegion().calendar);
        QCOMPARE(d.location.name, buildRegion().placeNameAr);
        QCOMPARE(d.location.lat, buildRegion().lat);
        QCOMPARE(d.location.lng, buildRegion().lng);
        QCOMPARE(d.textSize, QStringLiteral("large"));
        QCOMPARE(d.clockFormat, QStringLiteral("12"));
        QCOMPARE(d.mosqueName, QStringLiteral("مئذنة"));
        QVERIFY(d.features.maghribPivot && d.features.ramadanCountdown && d.features.configBackup);
        QVERIFY(!d.features.kioskLock && !d.features.qiblaDisplay && !d.features.announcementBanner);
    }

    // Phase 7: optional, so a schema 3 file written before it stays valid, silently.
    void updateAutoIsOptionalAndDefaultsToOn() {
        QJsonObject j = defaultsJson();
        QCOMPARE(j.value(QStringLiteral("update")).toObject().value(QStringLiteral("auto")), QJsonValue(true));
        j.remove(QStringLiteral("update"));
        ParseOutcome p = parseConfig(j);
        QCOMPARE(p.issues, QStringList());
        QVERIFY(p.config.updateAuto);
        j.insert(QStringLiteral("update"), QJsonObject());
        p = parseConfig(j);
        QCOMPARE(p.issues, QStringList());
        QVERIFY(p.config.updateAuto);
        j.insert(QStringLiteral("update"), QJsonObject{{"auto", false}});
        p = parseConfig(j);
        QCOMPARE(p.issues, QStringList());
        QVERIFY(!p.config.updateAuto);
        QVERIFY(parseConfig(configToJson(p.config)).config == p.config);
        QVERIFY(!(p.config == defaultConfig()));
        for (const QJsonValue& bad : {QJsonValue(QJsonObject{{"auto", "no"}}), QJsonValue(QJsonObject{{"auto", QJsonValue::Null}}), QJsonValue(1), QJsonValue(QJsonValue::Null)}) {
            j.insert(QStringLiteral("update"), bad);
            p = parseConfig(j);
            QCOMPARE(p.issues, QStringList{QStringLiteral("update.auto")});
            QVERIFY(p.config.updateAuto);
        }
        QVERIFY(allLeafKeys().contains(QStringLiteral("update.auto")));
    }

    // Every key of the old config (spec-domain.md "Config rules") is in v3, or is dropped by a named ruling.
    void everySpecKeyIsCarriedOrDroppedByRuling() {
        const QStringList specKeys = {"schemaVersion", "location", "method", "madhab", "fiqh", "marja", "onboardingCompleted",
                                      "locationAccuracyMeters", "locationSource", "locationFixedAt", "calendar",
                                      "calendarDayOffset", "maghribDelayMinutes", "mosqueName", "hideAsr", "hideIsha",
                                      "occasionOverride", "clockFormat", "adjustmentsMinutes", "announcementText",
                                      "announcementAutoHideSeconds", "supportContact", "imamName", "imamList", "settingsPinHash",
                                      "features"};
        // calendarDayOffset: the global offset is discarded (DIRECTOR-VERDICT "Hijri default"), replaced by hijriCorrection.
        // settingsPinHash: never in config.json (DIRECTOR-VERDICT "Persistence": secrets.json; work order 3A "no PIN hash").
        const QStringList droppedByRuling = {"calendarDayOffset", "settingsPinHash"};
        const QJsonObject j = defaultsJson();
        for (const QString& k : specKeys) {
            if (droppedByRuling.contains(k)) QVERIFY2(!j.contains(k), qPrintable(k));
            else QVERIFY2(j.contains(k), qPrintable(k));
        }
        for (const char* k : {"zone", "textSize", "hijriCorrection"}) QVERIFY(j.contains(QLatin1String(k)));
        // Old feature flags: largeText became textSize, settingsPin is asked of the secrets store; the rest are carried.
        const QJsonObject f = j.value(QStringLiteral("features")).toObject();
        for (const char* k : {"maghribPivot", "ramadanCountdown", "configBackup", "announcementBanner", "qiblaDisplay",
                              "autoContentToday", "autoLaunch", "kioskLock"})
            QVERIFY2(f.contains(QLatin1String(k)), k);
        QVERIFY(!f.contains(QStringLiteral("largeText")));
        QVERIFY(!f.contains(QStringLiteral("settingsPin")));
        // Every settings key of spec-renderer-2 that lives in config.
        for (const char* k : {"mosqueName", "imamList", "imamName", "clockFormat", "occasionOverride", "announcementText",
                              "announcementAutoHideSeconds", "method", "calendar", "adjustmentsMinutes", "location", "features",
                              "supportContact", "locationAccuracyMeters", "locationSource", "locationFixedAt"})
            QVERIFY2(j.contains(QLatin1String(k)), k);
    }

    void noSecretEverInTheFile() {
        QJsonObject j = defaultsJson();
        j.insert(QStringLiteral("settingsPinHash"), QStringLiteral("0123456789abcdef$") + QString(128, QLatin1Char('a')));
        j.insert(QStringLiteral("deviceTokens"), QJsonArray{QStringLiteral("abc")});
        QJsonObject f = j.value(QStringLiteral("features")).toObject();
        f.insert(QStringLiteral("settingsPin"), true);
        j.insert(QStringLiteral("features"), f);
        const QByteArray out = serializeConfig(parseConfig(j).config);
        for (const char* bad : {"Pin", "pin\"", "Hash", "hash", "token", "Token", "abcdef$"}) QVERIFY2(!out.contains(bad), bad);
    }

    void unknownKeysAreDropped() {
        QJsonObject j = defaultsJson();
        j.insert(QStringLiteral("evil"), QStringLiteral("x"));
        QJsonObject f = j.value(QStringLiteral("features")).toObject();
        f.insert(QStringLiteral("dhikrCounter"), true);
        j.insert(QStringLiteral("features"), f);
        const ParseOutcome p = parseConfig(j);
        QCOMPARE(p.issues, QStringList());
        QVERIFY(!configToJson(p.config).contains(QStringLiteral("evil")));
        QVERIFY(!configToJson(p.config).value(QStringLiteral("features")).toObject().contains(QStringLiteral("dhikrCounter")));
    }

    void locationBounds_data() {
        QTest::addColumn<QJsonValue>("lat");
        QTest::addColumn<QJsonValue>("lng");
        QTest::addColumn<bool>("ok");
        QTest::newRow("bahrain") << QJsonValue(26.2) << QJsonValue(50.6) << true;
        QTest::newRow("poles") << QJsonValue(90) << QJsonValue(-180) << true;
        QTest::newRow("zero-zero") << QJsonValue(0) << QJsonValue(0) << false;
        QTest::newRow("lat-0-ok") << QJsonValue(0) << QJsonValue(30) << true;
        QTest::newRow("lat-91") << QJsonValue(91) << QJsonValue(30) << false;
        QTest::newRow("lng-181") << QJsonValue(10) << QJsonValue(181) << false;
        QTest::newRow("null-lat") << QJsonValue(QJsonValue::Null) << QJsonValue(44.0) << false;
        QTest::newRow("string-lat") << QJsonValue(QStringLiteral("32")) << QJsonValue(44.0) << false;
        QTest::newRow("huge") << QJsonValue(1e308) << QJsonValue(44.0) << false;
    }
    void locationBounds() {
        QFETCH(QJsonValue, lat);
        QFETCH(QJsonValue, lng);
        QFETCH(bool, ok);
        const ParseOutcome p = parseWith(QStringLiteral("location"),
                                         QJsonObject{{"lat", lat}, {"lng", lng}, {"name", QStringLiteral("مكان")}});
        QCOMPARE(p.issues.contains(QStringLiteral("location")), !ok);
        if (ok) QCOMPARE(p.config.location.lat, lat.toDouble());
        else QVERIFY(p.config.location.lat == defaultConfig().location.lat && p.config.location.name == defaultConfig().location.name);
        // Strict path agrees.
        Config c = defaultConfig();
        c.location.lat = lat.isDouble() ? lat.toDouble() : std::numeric_limits<double>::quiet_NaN();
        c.location.lng = lng.toDouble();
        QCOMPARE(validateConfig(c).contains(QStringLiteral("location")), !ok);
    }

    void numberBounds_data() {
        QTest::addColumn<QString>("parent");
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<bool>("ok");
        const QString top;
        const QString adj = QStringLiteral("adjustmentsMinutes");
        QTest::newRow("adj+60") << adj << "fajr" << QJsonValue(60) << true;
        QTest::newRow("adj-60") << adj << "isha" << QJsonValue(-60) << true;
        QTest::newRow("adj+61") << adj << "fajr" << QJsonValue(61) << false;
        QTest::newRow("adj-61") << adj << "asr" << QJsonValue(-61) << false;
        QTest::newRow("adj-frac") << adj << "dhuhr" << QJsonValue(1.5) << false;
        QTest::newRow("adj-1e12") << adj << "maghrib" << QJsonValue(1e12) << false;
        QTest::newRow("delay0") << top << "maghribDelayMinutes" << QJsonValue(0) << true;
        QTest::newRow("delay60") << top << "maghribDelayMinutes" << QJsonValue(60) << true;
        QTest::newRow("delay61") << top << "maghribDelayMinutes" << QJsonValue(61) << false;
        QTest::newRow("delay-1") << top << "maghribDelayMinutes" << QJsonValue(-1) << false;
        QTest::newRow("hide3600") << top << "announcementAutoHideSeconds" << QJsonValue(3600) << true;
        QTest::newRow("hide3601") << top << "announcementAutoHideSeconds" << QJsonValue(3601) << false;
        QTest::newRow("acc-neg") << top << "locationAccuracyMeters" << QJsonValue(-1) << false;
        QTest::newRow("acc-null") << top << "locationAccuracyMeters" << QJsonValue(QJsonValue::Null) << true;
        QTest::newRow("acc-12.6") << top << "locationAccuracyMeters" << QJsonValue(12.6) << true;
    }
    void numberBounds() {
        QFETCH(QString, parent);
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(bool, ok);
        const ParseOutcome p = parent.isEmpty() ? parseWith(key, value) : parseWithin(parent, key, value);
        const QString leaf = parent.isEmpty() ? key : parent + QLatin1Char('.') + key;
        QCOMPARE(p.issues.contains(leaf), !ok);
        QCOMPARE(validateConfig(p.config), QStringList());
        if (ok && value.isDouble() && parent.isEmpty() && key == QLatin1String("locationAccuracyMeters"))
            QCOMPARE(*p.config.locationAccuracyMeters, 13);
    }

    void strictValidatorRejectsOutOfRange() {
        Config c = defaultConfig();
        c.adjustmentsMinutes[0] = 61;
        c.maghribDelayMinutes = 61;
        c.announcementAutoHideSeconds = -1;
        c.zone = QStringLiteral("../etc/passwd");
        c.method = QStringLiteral("jafari");  // case-sensitive
        c.calendar = QStringLiteral("islamic");  // legacy ids only on the lenient path
        c.textSize = QStringLiteral("huge");
        c.clockFormat = QStringLiteral("13");
        c.hijriCorrection = HijriCorrection{1501, 1, 1};
        const QStringList bad = validateConfig(c);
        for (const char* k : {"adjustmentsMinutes.fajr", "maghribDelayMinutes", "announcementAutoHideSeconds", "zone", "method",
                              "calendar", "textSize", "clockFormat", "hijriCorrection"})
            QVERIFY2(bad.contains(QLatin1String(k)), k);
    }

    void hijriCorrectionRules() {
        auto corr = [](QJsonValue y, QJsonValue m, QJsonValue d) {
            return parseWith(QStringLiteral("hijriCorrection"), QJsonObject{{"year", y}, {"month", m}, {"deltaDays", d}});
        };
        ParseOutcome p = corr(1447, 9, 1);
        QVERIFY(p.config.hijriCorrection && p.config.hijriCorrection->deltaDays == 1);
        QCOMPARE(p.issues, QStringList());
        p = corr(1447, 9, 0);  // "no correction"
        QVERIFY(!p.config.hijriCorrection);
        QCOMPARE(p.issues, QStringList());
        for (const auto& bad : {corr(1355, 1, 1), corr(1501, 1, 1), corr(1447, 13, 1), corr(1447, 0, 1), corr(1447, 1, 2),
                                corr(1447, 1, -2), corr(1447.5, 1, 1)}) {
            QVERIFY(!bad.config.hijriCorrection);
            QVERIFY(bad.issues.contains(QStringLiteral("hijriCorrection")));
        }
        Config c = defaultConfig();
        c.hijriCorrection = HijriCorrection{1447, 9, 0};
        normalizeConfig(c);
        QVERIFY(!c.hijriCorrection);
    }

    void legacyCalendarIdsAreMappedOnRead() {
        ParseOutcome p = parseWith(QStringLiteral("calendar"), QStringLiteral("islamic-tbla"));
        QCOMPARE(p.config.calendar, QStringLiteral("islamic-civil"));
        QVERIFY(p.issues.contains(QStringLiteral("calendar")));
        p = parseWith(QStringLiteral("calendar"), QStringLiteral("Jafari "));
        QCOMPARE(p.config.calendar, QStringLiteral("jafari"));
        QVERIFY(p.issues.contains(QStringLiteral("calendar")));
    }

    void textRules() {
        // Trimmed and cut to the limit on read; never split a surrogate pair.
        const QString emoji = QString::fromUcs4(U"\U0001F54C", 1);  // two UTF-16 units
        ParseOutcome p = parseWith(QStringLiteral("mosqueName"), QString(119, QChar(0x0645)) + emoji);
        QCOMPARE(p.config.mosqueName.size(), 119);
        QVERIFY(!p.config.mosqueName.at(118).isHighSurrogate());
        QCOMPARE(validateConfig(p.config), QStringList());
        // A non-WallText (bidi override, zero-width space, invisible-only) gets the default.
        for (const QString& bad : {QStringLiteral("مسجد\u202E"), QStringLiteral("\u200B"), QStringLiteral("\u3164")}) {
            p = parseWith(QStringLiteral("mosqueName"), bad);
            QCOMPARE(p.config.mosqueName, QStringLiteral("مئذنة"));
            QVERIFY(p.issues.contains(QStringLiteral("mosqueName")));
        }
        p = parseWith(QStringLiteral("announcementText"), QStringLiteral("  "));
        QCOMPARE(p.config.announcementText, QString());
        QCOMPARE(p.issues, QStringList());
        // Strict path: too long is refused, never cut.
        Config c = defaultConfig();
        c.announcementText = QString(241, QChar(0x0628));
        QVERIFY(validateConfig(c).contains(QStringLiteral("announcementText")));
        c = defaultConfig();
        c.mosqueName = QStringLiteral("  ");
        normalizeConfig(c);
        QCOMPARE(c.mosqueName, QStringLiteral("مئذنة"));
    }

    void imamListRules() {
        QJsonArray a;
        a.append(QStringLiteral(" Ali "));
        a.append(QStringLiteral("ali"));
        a.append(QStringLiteral(""));
        a.append(QStringLiteral("حسن"));
        ParseOutcome p = parseWith(QStringLiteral("imamList"), a);
        QCOMPARE(p.config.imamList, (QStringList{QStringLiteral("Ali"), QStringLiteral("حسن")}));
        QJsonArray many;
        for (int i = 0; i < 50; ++i) many.append(QStringLiteral("imam ") + QString::number(i));
        p = parseWith(QStringLiteral("imamList"), many);
        QCOMPARE(p.config.imamList.size(), kMaxImamList);
        QVERIFY(p.issues.contains(QStringLiteral("imamList")));
        Config c = defaultConfig();
        c.imamList = QStringList{QStringLiteral("a"), QStringLiteral("A")};
        QVERIFY(validateConfig(c).contains(QStringLiteral("imamList")));
        normalizeConfig(c);
        QCOMPARE(c.imamList, QStringList{QStringLiteral("a")});
        // 16 KB UTF-8 budget (measured, not the old len*4 estimate): 40 names of 120 three-byte letters = 14,400 B still fit, so
        // within the other limits the budget never binds; it stays as a guard.
        c.imamList.clear();
        for (int i = 0; i < kMaxImamList; ++i) c.imamList.append(QString(kMaxImamName - 1, QChar(0x4E00)) + QChar(0x4E01 + i));
        QCOMPARE(validateConfig(c), QStringList());
    }

    void verdictOfFileBytes_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<int>("minVersion");
        QTest::addColumn<int>("verdict");
        const int intact = int(storage::Verdict::Intact);
        const int corrupt = int(storage::Verdict::Corrupt);
        const int keep = int(storage::Verdict::KeepUntouched);
        QTest::newRow("v3") << QByteArray("{\"schemaVersion\":3}") << 3 << intact;
        QTest::newRow("v4") << QByteArray("{\"schemaVersion\":4}") << 3 << keep;
        QTest::newRow("v1e99") << QByteArray("{\"schemaVersion\":1e99}") << 3 << keep;
        QTest::newRow("string-4") << QByteArray("{\"schemaVersion\":\"4\"}") << 3 << corrupt;
        QTest::newRow("v3.5") << QByteArray("{\"schemaVersion\":3.5}") << 3 << corrupt;
        QTest::newRow("missing") << QByteArray("{\"mosqueName\":\"x\"}") << 3 << corrupt;
        QTest::newRow("v0") << QByteArray("{\"schemaVersion\":0}") << 3 << corrupt;
        QTest::newRow("v2-no-chain") << QByteArray("{\"schemaVersion\":2}") << 3 << corrupt;
        QTest::newRow("v2-chain") << QByteArray("{\"schemaVersion\":2}") << 2 << intact;
        QTest::newRow("array") << QByteArray("[3]") << 3 << corrupt;
        QTest::newRow("torn") << QByteArray("{\"schemaVersion\":3,\"mos") << 3 << corrupt;
        QTest::newRow("empty") << QByteArray() << 3 << corrupt;
        QTest::newRow("nul") << QByteArray("\0\0\0", 3) << 3 << corrupt;
        QByteArray big = "{\"schemaVersion\":3,\"x\":\"";
        big.append(QByteArray(kMaxFileBytes, 'a'));
        big.append("\"}");
        QTest::newRow("oversize") << big << 3 << corrupt;
    }
    void verdictOfFileBytes() {
        QFETCH(QByteArray, bytes);
        QFETCH(int, minVersion);
        QFETCH(int, verdict);
        QCOMPARE(int(judgeConfigBytes(bytes, minVersion)), verdict);
    }

    // Property: any damage to a valid config gives a valid config, and the repaired config round-trips with no issue.
    void propertyMutatedConfigsAlwaysRepairToValid() {
        QRandomGenerator r(0x3A3A);
        int withIssues = 0;
        const int kRuns = 20000;
        for (int i = 0; i < kRuns; ++i) {
            const QJsonObject start = r.bounded(2) ? defaultsJson() : configToJson(randomValidConfig(r));
            const QJsonObject damaged = mutated(r, start);
            const ParseOutcome p = parseConfig(damaged);
            const QStringList bad = validateConfig(p.config);
            if (!bad.isEmpty()) QFAIL(qPrintable(QStringLiteral("run %1 invalid after parse: %2 input %3")
                                                     .arg(i).arg(bad.join(','), QString::fromUtf8(QJsonDocument(damaged).toJson(QJsonDocument::Compact)))));
            const ParseOutcome again = parseConfig(QJsonDocument::fromJson(serializeConfig(p.config)).object());
            if (!again.issues.isEmpty() || !(again.config == p.config))
                QFAIL(qPrintable(QStringLiteral("run %1 does not round-trip: %2").arg(i).arg(again.issues.join(','))));
            if (!p.issues.isEmpty()) ++withIssues;
        }
        qInfo("property runs=%d repaired=%d", kRuns, withIssues);
        QVERIFY(withIssues > kRuns / 2);  // the generator really damages things
    }

    // Property: strict path. Random valid configs validate, and serialize -> parse is the identity (doubles included).
    void propertyValidConfigsRoundTripExactly() {
        QRandomGenerator r(0x5EED);
        for (int i = 0; i < 5000; ++i) {
            Config c = randomValidConfig(r);
            normalizeConfig(c);
            QCOMPARE(validateConfig(c), QStringList());
            const ParseOutcome p = parseConfig(QJsonDocument::fromJson(serializeConfig(c)).object());
            QCOMPARE(p.issues, QStringList());
            QVERIFY(p.config == c);
            QCOMPARE(p.config.location.lat, c.location.lat);  // bit-exact double round trip
            QCOMPARE(judgeConfigBytes(serializeConfig(c), kSchemaVersion), storage::Verdict::Intact);
        }
    }

    // Property: random bytes (mostly JSON-shaped) never crash the verdict, and whatever is judged Intact parses to a valid config.
    void propertyGarbageBytesGetADefinedVerdict() {
        QRandomGenerator r(0xBADC0DE);
        static const char* tokens[] = {"{", "}", "[", "]", ",", ":", "\"schemaVersion\"", "3", "4", "\"location\"", "{\"lat\":",
                                       "1e999", "-0", "null", "true", "\"\\u0000\"", "\"\\ud800\"", "\xff", "\xd8\xa7", " ", "\""};
        int intact = 0;
        for (int i = 0; i < 20000; ++i) {
            QByteArray b;
            if (i % 3 == 0) {
                b = serializeConfig(defaultConfig());
                const int cuts = r.bounded(1, 4);
                for (int k = 0; k < cuts && !b.isEmpty(); ++k) {
                    const int pos = r.bounded(b.size());
                    if (r.bounded(2)) b[pos] = char(r.bounded(256));
                    else b.truncate(pos);
                }
            } else {
                b = "{\"schemaVersion\":3,";
                const int n = r.bounded(30);
                for (int k = 0; k < n; ++k) b.append(tokens[r.bounded(int(std::size(tokens)))]);
            }
            const storage::Verdict v = judgeConfigBytes(b, kSchemaVersion);
            if (v == storage::Verdict::Intact) {
                ++intact;
                const ParseOutcome p = parseConfig(QJsonDocument::fromJson(b).object());
                QCOMPARE(validateConfig(p.config), QStringList());
            }
        }
        qInfo("garbage runs=20000 judged_intact=%d", intact);
    }
};

QTEST_APPLESS_MAIN(TestConfigSchema)
#include "test_config_schema.moc"
