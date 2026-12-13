// Integration with work order 3A: every imported golden fixture, as JSON, goes through config::parseConfig (the lenient file path)
// with NO field issue, passes config::validateConfig (the strict mutation rules), and every mapped field survives unchanged.
#include <QtTest>

#include <QDir>
#include <QFile>

#include "config/schema.h"
#include "legacy_import/config_mapping.h"
#include "legacy_import/config_v3.h"
#include "legacy_import/errors.h"

using namespace mithnah;

namespace {
QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
}  // namespace

class TestLegacyConfigV3 : public QObject {
    Q_OBJECT
private slots:
    void everyFixtureIsAValidV3Config() {
        common::Result<legacy_import::CityIndex> cities =
            legacy_import::CityIndex::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")));
        QVERIFY(cities.ok());
        const legacy_import::MappingContext ctx{cities.value(), {QStringLiteral("sistani")}};
        const QString dir = QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config");
        int checked = 0;
        for (const QString& f : QDir(dir).entryList({QStringLiteral("*.input.json")}, QDir::Files, QDir::Name)) {
            common::Result<legacy_import::ImportedConfig> r = legacy_import::importLegacyConfig(readFile(dir + QLatin1Char('/') + f), ctx);
            if (!r.ok()) continue;  // future-schema: nothing to hand over
            const QJsonObject mapped = legacy_import::mappedConfigToJson(r.value().config);
            const config::ParseOutcome p = config::parseConfig(mapped);
            QVERIFY2(p.issues.isEmpty(), qPrintable(f + QStringLiteral(": ") + p.issues.join(QLatin1Char(','))));
            common::Result<config::Config> v3 = legacy_import::toConfigV3(r.value().config);
            QVERIFY2(v3.ok(), qPrintable(f));
            QVERIFY(v3.value() == p.config);
            const QJsonObject back = config::configToJson(v3.value());
            for (const QString& key : mapped.keys()) {
                QVERIFY2(back.value(key) == mapped.value(key), qPrintable(f + QStringLiteral(": field ") + key + QStringLiteral(" changed")));
            }
            QVERIFY(!v3.value().hijriCorrection.has_value());  // the old global offset never becomes a correction
            ++checked;
        }
        QCOMPARE(checked, 12);
    }

    // The adapter refuses a mapping that schema v3 would repair (a mapping bug must not hide behind a default).
    void adapterRefusesWhatV3WouldRepair() {
        legacy_import::MappedConfig bad;
        bad.lat = 32;
        bad.lng = 44;
        bad.locationName = QStringLiteral("Najaf");
        bad.zone = QStringLiteral("Asia/Baghdad");
        bad.method = QStringLiteral("Jafari");
        bad.madhab = QStringLiteral("Shafi");
        bad.fiqh = QStringLiteral("shia");
        bad.calendar = QStringLiteral("jafari");
        bad.mosqueName = QStringLiteral("مسجد");
        bad.occasionOverride = QStringLiteral("auto");
        bad.clockFormat = QStringLiteral("24");
        bad.textSize = QStringLiteral("large");
        QVERIFY(legacy_import::toConfigV3(bad).ok());
        bad.textSize = QStringLiteral("huge");
        common::Result<config::Config> r = legacy_import::toConfigV3(bad);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(config::kErrInvalidValue));
        QVERIFY(QString::fromStdString(r.error().message).contains(QStringLiteral("textSize")));
    }

    // Phase 7, decision 5: a settings file exported by the old app is a plain copy of its prayer-config.json.
    void oldAppExportBecomesAConfig() {
        const auto cities = legacy_import::CityIndex::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")));
        QVERIFY(cities.ok());
        const legacy_import::MappingContext ctx{cities.value(), {QStringLiteral("sistani")}};
        const QString dir = QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config/");
        const QByteArray bytes = readFile(dir + QStringLiteral("typical-v2.input.json"));
        config::Config current = config::defaultConfig();
        current.updateAuto = false;
        const auto r = legacy_import::importLegacyExport(bytes, ctx, current);
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        const config::Config& c = r.value().config;
        QCOMPARE(c.mosqueName, QStringLiteral("حسينية الإمام الحسن"));
        QCOMPARE(c.adjustmentsMinutes.at(4), 4);
        QVERIFY(!c.updateAuto);  // unknown to the old app: this wall's choice stays
        QCOMPARE(config::validateConfig(c), QStringList());
        // The PIN hash appears nowhere: not in the config, not in the notices.
        QString all = QString::fromUtf8(config::serializeConfig(c));
        bool kioskNotice = false;
        for (const auto& n : r.value().notices) {
            all += n.code + n.field + n.detail;
            QVERIFY(n.code != QLatin1String(legacy_import::kNoticePinDropped));
            kioskNotice = kioskNotice || n.code == QLatin1String(legacy_import::kNoticeKioskLockOff);
        }
        QVERIFY(!all.contains(QStringLiteral("67d27b6b")) && !all.contains(QStringLiteral("settingsPinHash")));

        // The old wall had the kiosk lock on. Here it follows this wall: off stays off and is said, on stays on (a file must not unlock it).
        QVERIFY(!c.features.kioskLock && kioskNotice);
        config::Config lockedWall = current;
        lockedWall.features.kioskLock = true;
        const auto onLocked = legacy_import::importLegacyExport(bytes, ctx, lockedWall);
        QVERIFY(onLocked.ok() && onLocked.value().config.features.kioskLock);
        for (const auto& n : onLocked.value().notices) QVERIFY(n.code != QLatin1String(legacy_import::kNoticeKioskLockOff));

        // The month correction survives only under the calendar it was made for.
        current.calendar = c.calendar;
        current.hijriCorrection = config::HijriCorrection{1448, 6, 1};
        const auto kept = legacy_import::importLegacyExport(bytes, ctx, current).value().config.hijriCorrection;
        QVERIFY(kept && kept->year == 1448 && kept->month == 6 && kept->deltaDays == 1);
        current.calendar = c.calendar == QLatin1String("jafari") ? QStringLiteral("umm-al-qura") : QStringLiteral("jafari");
        QVERIFY(!legacy_import::importLegacyExport(bytes, ctx, current).value().config.hijriCorrection.has_value());

        // Every real old file is recognised, whatever its version or damage to single fields.
        int accepted = 0;
        for (const QString& f : QDir(dir).entryList({QStringLiteral("*.input.json")}, QDir::Files, QDir::Name)) {
            if (legacy_import::importLegacyExport(readFile(dir + f), ctx, config::defaultConfig()).ok()) ++accepted;
            else qInfo().noquote() << "not an export:" << f;
        }
        QVERIFY2(accepted >= 11, qPrintable(QString::number(accepted)));
    }

    // Ruling 109: an export of an old build that wrote schemaVersion as a string is the old app's, read as Number(v) || 0 like stage 1 does.
    void aStringSchemaVersionIsTheOldAppsToo() {
        const auto cities = legacy_import::CityIndex::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")));
        const legacy_import::MappingContext ctx{cities.value(), {QStringLiteral("sistani")}};
        const QString dir = QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config/");
        const QByteArray real = readFile(dir + QStringLiteral("schema-string.input.json"));
        QJsonObject o = QJsonDocument::fromJson(real).object();
        QCOMPARE(o.value(QStringLiteral("schemaVersion")), QJsonValue(QStringLiteral("2")));
        QVERIFY(legacy_import::isLegacyExport(o));
        const auto r = legacy_import::importLegacyExport(real, ctx, config::defaultConfig());
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().config.mosqueName, QStringLiteral("مئذنة"));
        // the same file as a number gives the same settings
        QJsonObject asNumber = o;
        asNumber.insert(QStringLiteral("schemaVersion"), 2);
        const QByteArray numberBytes = QJsonDocument(asNumber).toJson();
        QVERIFY(legacy_import::importLegacyExport(numberBytes, ctx, config::defaultConfig()).value().config == r.value().config);

        struct Case { QJsonValue version; bool legacy; };
        const QVector<Case> cases = {
            {QStringLiteral("1"), true}, {QStringLiteral("0"), true}, {QStringLiteral(" 2 "), true}, {QStringLiteral("2.0"), true},
            {QStringLiteral(""), true},      // Number("") = 0
            {QStringLiteral("abc"), true},   // NaN || 0 = 0, as the old app and stage 1 read it
            {QStringLiteral("3"), false}, {QStringLiteral("2.5"), false}, {QStringLiteral("-1"), false}, {QStringLiteral("Infinity"), false},
            {1, true}, {3, false},
            {true, false}, {QJsonValue::Null, false}, {QJsonArray{1}, false}, {QJsonObject{}, false},  // never written by the old app
        };
        for (const Case& c : cases) {
            o.insert(QStringLiteral("schemaVersion"), c.version);
            const QByteArray what = QJsonDocument(QJsonObject{{QStringLiteral("v"), c.version}}).toJson(QJsonDocument::Compact);
            QVERIFY2(legacy_import::isLegacyExport(o) == c.legacy, what.constData());
            // the gate and stage 1 never disagree the dangerous way: what the gate lets through, stage 1 reads
            if (c.legacy) QVERIFY2(legacy_import::importLegacyExport(QJsonDocument(o).toJson(), ctx, config::defaultConfig()).ok(), what.constData());
        }
    }

    void otherFilesAreNotOldExports() {
        const auto cities = legacy_import::CityIndex::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")));
        const legacy_import::MappingContext ctx{cities.value(), {QStringLiteral("sistani")}};
        const auto codeFor = [&](const QByteArray& b) {
            const auto r = legacy_import::importLegacyExport(b, ctx, config::defaultConfig());
            return r.ok() ? QStringLiteral("ok") : QString::fromStdString(r.error().code);
        };
        const QString corrupt = QString::fromLatin1(legacy_import::kErrCorrupt);
        QCOMPARE(codeFor("{}"), corrupt);  // the mapping alone would turn this into a full set of defaults
        QCOMPARE(codeFor("[]"), corrupt);
        QCOMPARE(codeFor("{\"torn"), corrupt);
        QCOMPARE(codeFor("{\"schemaVersion\":2,\"mosqueName\":\"x\"}"), corrupt);
        QCOMPARE(codeFor("{\"format\":\"mithnah.custom-content\",\"method\":\"Jafari\",\"location\":{\"lat\":32,\"lng\":44}}"), corrupt);
        QCOMPARE(codeFor("{\"method\":\"Jafari\",\"location\":{\"lat\":\"32\",\"lng\":44}}"), corrupt);
        QCOMPARE(codeFor("{\"method\":\"Jafari\",\"location\":{\"lat\":32,\"lng\":44}}"), QStringLiteral("ok"));
        // this app's own v3 config is not for this door
        QCOMPARE(codeFor(config::serializeConfig(config::defaultConfig())), QString::fromLatin1(legacy_import::kErrFutureSchema));
    }
};

QTEST_APPLESS_MAIN(TestLegacyConfigV3)
#include "test_legacy_import_config_v3.moc"
