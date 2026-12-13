// Phase 7 ruling 173 (as kept by 185; the method repair of 188): only a true first run takes the build's region defaults. A config imported from the old app and
// a config this app already wrote keep their own place, zone and method, whatever region the build was made for.
//
// The values below are the old app's Najaf defaults and a third place; in a build for another region they differ from buildRegion(),
// so a fallback to the build's defaults anywhere in these paths fails here.
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include "config/region_profile.h"
#include "config/schema.h"
#include "config_test_support.h"
#include "legacy_import/city_index.h"
#include "legacy_import/config_mapping.h"
#include "legacy_import/config_v3.h"

using namespace mithnah;
using namespace configtest;
using config::Config;
using config::LoadState;
using storage::MemoryFileOps;

namespace {

common::FakeClock clockAt() { return common::FakeClock(common::UtcMs{kT0}, 3 * 3600); }

QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

const legacy_import::CityIndex& cities() {
    static const legacy_import::CityIndex c =
        legacy_import::CityIndex::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json"))).value();
    return c;
}

/// The old app's prayer-config.json through the importer to the v3 config, as the first-run import does.
Config imported(const QByteArray& legacyBytes) {
    const auto mapped = legacy_import::importLegacyConfig(legacyBytes, {cities(), {QStringLiteral("sistani")}});
    if (!mapped.ok()) return Config();
    const auto v3 = legacy_import::toConfigV3(mapped.value().config);
    return v3.ok() ? v3.value() : Config();
}

}  // namespace

class TestConfigRegionKeep : public QObject {
    Q_OBJECT

private slots:
    // The old app saved its own defaults (Najaf, method Jafari); the import keeps them and takes the zone of the nearest city.
    void anImportedNajafConfigKeepsNajaf() {
        const Config c = imported(QByteArrayLiteral(
            "{\"schemaVersion\":2,\"location\":{\"lat\":32.0256,\"lng\":44.3269,\"name\":\"Najaf\"},\"method\":\"Jafari\","
            "\"calendar\":\"jafari\",\"onboardingCompleted\":true}"));
        QCOMPARE(c.location.lat, 32.0256);
        QCOMPARE(c.location.lng, 44.3269);
        QCOMPARE(c.location.name, QStringLiteral("Najaf"));
        QCOMPARE(c.zone, QStringLiteral("Asia/Baghdad"));
        QCOMPARE(c.method, QStringLiteral("Jafari"));
        QCOMPARE(c.calendar, QStringLiteral("jafari"));
    }

    // An old file with no place and no method at all: the OLD app's defaults apply (Najaf, Jafari), never the build's region.
    void anImportedEmptyConfigTakesTheOldAppsDefaultsNotTheRegion() {
        const Config c = imported(QByteArrayLiteral("{\"schemaVersion\":2}"));
        QCOMPARE(c.location.lat, 32.0256);
        QCOMPARE(c.location.lng, 44.3269);
        QCOMPARE(c.zone, QStringLiteral("Asia/Baghdad"));
        QCOMPARE(c.method, QStringLiteral("Jafari"));
        QCOMPARE(c.calendar, QStringLiteral("jafari"));
    }

    // A config this app already wrote (here Tehran) is loaded as it is.
    void anExistingConfigKeepsItsOwnPlaceZoneAndMethod() {
        Config own = config::defaultConfig();
        own.location = config::Location{35.6892, 51.389, QStringLiteral("طهران")};
        own.zone = QStringLiteral("Asia/Tehran");
        own.method = QStringLiteral("Tehran");
        own.calendar = QStringLiteral("islamic-civil");
        own.onboardingCompleted = true;
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(own));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Loaded);
        QVERIFY(rig.store.config() == own);
        QVERIFY(rig.store.config().zone != config::buildRegion().zone);
    }

    // The same for an existing Najaf config in a build for another region: it is not "upgraded" to the build's region.
    void anExistingNajafConfigStaysNajaf() {
        Config own = config::defaultConfig();
        own.location = config::Location{32.0256, 44.3269, QStringLiteral("النجف")};
        own.zone = QStringLiteral("Asia/Baghdad");
        own.method = QStringLiteral("Jafari");
        own.onboardingCompleted = true;
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(own));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Loaded);
        QVERIFY(rig.store.config() == own);
    }

    // Ruling 188: a broken method beside the file's own valid point (Tehran) takes what region detection gives there, not the build
    // region's method; the repair is still reported (the wall's warning).
    void aBrokenMethodWithAValidPointFollowsRegionDetection() {
        QJsonObject j = config::configToJson(config::defaultConfig());
        j.insert(QStringLiteral("location"), QJsonObject{{QStringLiteral("lat"), 35.6892}, {QStringLiteral("lng"), 51.389},
                                                          {QStringLiteral("name"), QStringLiteral("طهران")}});
        j.insert(QStringLiteral("zone"), QStringLiteral("Asia/Tehran"));
        j.insert(QStringLiteral("method"), QStringLiteral("NoSuchMethod"));
        MemoryFileOps fs;
        fs.putDurable(kConfig, QJsonDocument(j).toJson());
        const auto clk = clockAt();
        Rig rig(fs, clk);
        const config::LoadReport report = rig.store.load();
        QCOMPARE(report.state, LoadState::Loaded);
        QCOMPARE(rig.store.config().method, QStringLiteral("Tehran"));
        QVERIFY(rig.store.config().method != config::buildRegion().method);
        QCOMPARE(rig.store.config().location.lat, 35.6892);
        QVERIFY2(report.issues.contains(QStringLiteral("method")), qPrintable(report.issues.join(QLatin1Char(','))));
    }

    // Ruling 188: with the point broken too, the method is the build region's (and both repairs are reported).
    void aBrokenMethodWithABrokenPointTakesTheRegionsMethod() {
        QJsonObject j = config::configToJson(config::defaultConfig());
        j.insert(QStringLiteral("location"), QJsonObject{{QStringLiteral("lat"), 135.0}, {QStringLiteral("lng"), 51.389}});
        j.insert(QStringLiteral("method"), 7);
        const config::ParseOutcome p = config::parseConfig(j);
        QCOMPARE(p.config.method, config::buildRegion().method);
        QCOMPARE(p.config.location.lat, config::buildRegion().lat);
        QVERIFY2(p.issues.contains(QStringLiteral("method")) && p.issues.contains(QStringLiteral("location")),
                 qPrintable(p.issues.join(QLatin1Char(','))));
    }

    // Only a true first run (no file at all) takes the build's region.
    void onlyAFirstRunTakesTheRegion() {
        MemoryFileOps fs;
        const auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::FirstRun);
        const config::RegionProfile& r = config::buildRegion();
        const Config& c = rig.store.config();
        QCOMPARE(c.location.lat, r.lat);
        QCOMPARE(c.location.lng, r.lng);
        QCOMPARE(c.location.name, r.placeNameAr);
        QCOMPARE(c.zone, r.zone);
        QCOMPARE(c.method, r.method);
        QCOMPARE(c.calendar, r.calendar);
        QVERIFY(!c.onboardingCompleted);
    }
};

QTEST_GUILESS_MAIN(TestConfigRegionKeep)
#include "test_config_region_keep.moc"
