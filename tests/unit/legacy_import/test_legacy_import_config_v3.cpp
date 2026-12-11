// Integration with work order 3A: every imported golden fixture, as JSON, goes through config::parseConfig (the lenient file path)
// with NO field issue, passes config::validateConfig (the strict mutation rules), and every mapped field survives unchanged.
#include <QtTest>

#include <QDir>
#include <QFile>

#include "config/schema.h"
#include "legacy_import/config_mapping.h"
#include "legacy_import/config_v3.h"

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
};

QTEST_APPLESS_MAIN(TestLegacyConfigV3)
#include "test_legacy_import_config_v3.moc"
