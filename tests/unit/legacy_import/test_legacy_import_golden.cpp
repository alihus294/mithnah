// Golden tests of the legacy config importer.
//  Stage 1: for every tests/fixtures/legacy/prayer-config/<name>.input.json, parseLegacyConfig() must equal <name>.old-view.json, which
//           the OLD app's own coerce(migrate()) printed (oracle.js). A file the old app refused must give the matching error.
//  Stage 2: importLegacyConfig() must equal the hand-written <name>.expected.json (config and notices, in order).
// Plus: generated corrupt inputs (every truncation, non-object tops, BOM, size limit), schema versions, a mutation fuzz for totality,
// and the PIN-hash leak check.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>

#include <memory>

#include "legacy_import/city_index.h"
#include "legacy_import/config_mapping.h"
#include "legacy_import/config_v3.h"
#include "legacy_import/errors.h"
#include "legacy_import/legacy_config.h"

using namespace mithnah;
using namespace mithnah::legacy_import;

namespace {

const QString kFixtures = QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config");

QByteArray readFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray();
    return f.readAll();
}

QJsonObject readJson(const QString& path) { return QJsonDocument::fromJson(readFile(path)).object(); }

QString show(const QJsonValue& v) {
    if (v.isObject()) return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
    if (v.isArray()) return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
    return QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
}

// Names the first differing key, so a failure says which field broke.
QString firstDifference(const QJsonObject& got, const QJsonObject& want, const QString& prefix = QString()) {
    QStringList keys = got.keys() + want.keys();
    keys.removeDuplicates();
    keys.sort();
    for (const QString& k : keys) {
        const QJsonValue g = got.value(k);
        const QJsonValue w = want.value(k);
        if (g == w) continue;
        if (g.isObject() && w.isObject()) return firstDifference(g.toObject(), w.toObject(), prefix + k + QLatin1Char('.'));
        return prefix + k + QStringLiteral(": got ") + show(g) + QStringLiteral(" want ") + show(w);
    }
    return QString();
}

QStringList fixtureNames() {
    QStringList names;
    for (const QString& f : QDir(kFixtures).entryList({QStringLiteral("*.input.json")}, QDir::Files, QDir::Name)) {
        names << f.left(f.size() - int(sizeof(".input.json") - 1));
    }
    return names;
}

// The fake hash in typical-v2.input.json (gen-inputs.py): salt and scrypt part.
QStringList hashPieces() {
    const QJsonObject in = readJson(kFixtures + QStringLiteral("/typical-v2.input.json"));
    const QStringList parts = in.value(QStringLiteral("settingsPinHash")).toString().split(QLatin1Char('$'));
    return parts;
}

}  // namespace

class TestLegacyGolden : public QObject {
    Q_OBJECT

    std::unique_ptr<CityIndex> cities_;
    QStringList marjaIds_;

    MappingContext ctx() const { return MappingContext{*cities_, marjaIds_}; }

private slots:
    void initTestCase() {
        common::Result<CityIndex> c = CityIndex::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")));
        QVERIFY2(c.ok(), c.ok() ? "" : c.error().message.c_str());
        cities_ = std::make_unique<CityIndex>(std::move(c).value());
        QVERIFY(cities_->size() > 30000);
        const QJsonObject m = readJson(QStringLiteral(MITHNAH_CONTENT_DIR "/data/marjas.json"));
        for (const QJsonValue& v : m.value(QStringLiteral("marjas")).toArray()) marjaIds_ << v.toObject().value(QStringLiteral("id")).toString();
        QCOMPARE(marjaIds_.size(), 13);
        QVERIFY(fixtureNames().size() >= 12);
    }

    void stage1MatchesOldApp_data() {
        QTest::addColumn<QString>("name");
        for (const QString& n : fixtureNames()) QTest::newRow(qPrintable(n)) << n;
    }
    void stage1MatchesOldApp() {
        QFETCH(QString, name);
        const QJsonObject oracle = readJson(kFixtures + QLatin1Char('/') + name + QStringLiteral(".old-view.json"));
        QVERIFY2(!oracle.isEmpty(), "missing old-view fixture: run tests/fixtures/legacy/gen-old-views.sh");
        common::Result<LegacyView> view = parseLegacyConfig(readFile(kFixtures + QLatin1Char('/') + name + QStringLiteral(".input.json")));
        if (oracle.contains(QStringLiteral("oracleError"))) {
            QVERIFY2(!view.ok(), "the old app refused this file; the importer must too");
            QVERIFY(oracle.value(QStringLiteral("oracleError")).toString().contains(QStringLiteral("newer")));
            QCOMPARE(QString::fromStdString(view.error().code), QString::fromLatin1(kErrFutureSchema));
            return;
        }
        QVERIFY2(view.ok(), view.ok() ? "" : view.error().message.c_str());
        const QJsonObject got = legacyViewToJson(view.value());
        QVERIFY2(got == oracle, qPrintable(firstDifference(got, oracle)));
    }

    void stage2MatchesHandWrittenGolden_data() { stage1MatchesOldApp_data(); }
    void stage2MatchesHandWrittenGolden() {
        QFETCH(QString, name);
        const QJsonObject want = readJson(kFixtures + QLatin1Char('/') + name + QStringLiteral(".expected.json"));
        QVERIFY2(!want.isEmpty(), "missing expected fixture");
        common::Result<ImportedConfig> r = importLegacyConfig(readFile(kFixtures + QLatin1Char('/') + name + QStringLiteral(".input.json")), ctx());
        if (want.contains(QStringLiteral("error"))) {
            QVERIFY(!r.ok());
            QCOMPARE(QString::fromStdString(r.error().code), want.value(QStringLiteral("error")).toString());
            return;
        }
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        const QJsonObject gotConfig = mappedConfigToJson(r.value().config);
        const QJsonObject wantConfig = want.value(QStringLiteral("config")).toObject();
        QVERIFY2(gotConfig == wantConfig, qPrintable(firstDifference(gotConfig, wantConfig)));
        const QJsonArray gotNotices = noticesToJson(r.value().notices);
        const QJsonArray wantNotices = want.value(QStringLiteral("notices")).toArray();
        QVERIFY2(gotNotices == wantNotices, qPrintable(QStringLiteral("notices\n got  ") + show(gotNotices) + QStringLiteral("\n want ")
                                                       + show(wantNotices)));
    }

    // Every proper prefix of a real file is corrupt (none parses as an object), never a crash and never a partial import.
    void everyTruncationIsCorrupt() {
        const QByteArray full = readFile(kFixtures + QStringLiteral("/typical-v2.input.json"));
        QVERIFY(full.size() > 1000);
        const QByteArray trimmed = full.trimmed();
        for (int n = 0; n < trimmed.size(); ++n) {
            common::Result<LegacyView> r = parseLegacyConfig(trimmed.left(n));
            QVERIFY2(!r.ok(), qPrintable(QStringLiteral("prefix %1 parsed").arg(n)));
            QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrCorrupt));
        }
        QVERIFY(parseLegacyConfig(trimmed).ok());
    }

    void corruptInputs_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("empty") << QByteArray();
        static const char kGarbage[] = "\x00\xff\x13 not json";
        QTest::newRow("garbage") << QByteArray(kGarbage, int(sizeof(kGarbage)) - 1);
        QTest::newRow("null top") << QByteArray("null");
        QTest::newRow("array top") << QByteArray("[]");
        QTest::newRow("number top") << QByteArray("5");
        QTest::newRow("string top") << QByteArray("\"x\"");
        QTest::newRow("bom") << QByteArray("\xEF\xBB\xBF{\"schemaVersion\":2}");
        QTest::newRow("trailing garbage") << QByteArray("{\"schemaVersion\":2} x");
    }
    void corruptInputs() {
        QFETCH(QByteArray, bytes);
        common::Result<LegacyView> r = parseLegacyConfig(bytes);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrCorrupt));
    }

    // load(): raw.length > 1024 * 1024 is refused; exactly 1024 * 1024 characters is read.
    void sizeLimit() {
        const QByteArray head("{\"announcementText\":\"");
        const QByteArray tail("\"}");
        const int limit = 1024 * 1024;
        QByteArray atLimit = head + QByteArray(limit - head.size() - tail.size(), 'a') + tail;
        QCOMPARE(atLimit.size(), limit);
        QVERIFY(parseLegacyConfig(atLimit).ok());
        QByteArray over = head + QByteArray(limit - head.size() - tail.size() + 1, 'a') + tail;
        common::Result<LegacyView> r = parseLegacyConfig(over);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrTooLarge));
    }

    void schemaVersions_data() {
        QTest::addColumn<QByteArray>("version");
        QTest::addColumn<bool>("accepted");
        QTest::addColumn<bool>("largeTextForced");
        QTest::newRow("missing") << QByteArray() << true << true;
        QTest::newRow("0") << QByteArray("0") << true << true;
        QTest::newRow("1") << QByteArray("1") << true << true;
        QTest::newRow("1.5") << QByteArray("1.5") << true << true;
        QTest::newRow("-1") << QByteArray("-1") << true << true;
        QTest::newRow("2") << QByteArray("2") << true << false;
        QTest::newRow("\"2\"") << QByteArray("\"2\"") << true << false;
        QTest::newRow("null") << QByteArray("null") << true << true;
        QTest::newRow("\"x\"") << QByteArray("\"x\"") << true << true;
        QTest::newRow("2.5") << QByteArray("2.5") << false << false;
        QTest::newRow("3") << QByteArray("3") << false << false;
        QTest::newRow("\"3\"") << QByteArray("\"3\"") << false << false;
        QTest::newRow("1e9") << QByteArray("1e9") << false << false;
    }
    void schemaVersions() {
        QFETCH(QByteArray, version);
        QFETCH(bool, accepted);
        QFETCH(bool, largeTextForced);
        QByteArray doc("{\"features\":{\"largeText\":false}");
        if (!version.isEmpty()) doc += ",\"schemaVersion\":" + version;
        doc += "}";
        common::Result<LegacyView> r = parseLegacyConfig(doc);
        QCOMPARE(r.ok(), accepted);
        if (!accepted) {
            QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrFutureSchema));
            return;
        }
        QCOMPARE(r.value().feature("largeText"), largeTextForced);
    }

    // Totality: byte mutations of a real file either import (as a valid v3 config) or fail with a defined code. ASan/UBSan in CI.
    void mutationFuzz() {
        const QByteArray base = readFile(kFixtures + QStringLiteral("/out-of-bounds.input.json"));
        QRandomGenerator rng(20261212);
        const QList<std::string> codes = {kErrCorrupt, kErrTooLarge, kErrFutureSchema};
        int imported = 0;
        for (int round = 0; round < 3000; ++round) {
            QByteArray b = base;
            const int edits = 1 + int(rng.bounded(4));
            for (int e = 0; e < edits; ++e) {
                const int pos = int(rng.bounded(b.size()));
                switch (rng.bounded(3)) {
                case 0: b[pos] = char(rng.bounded(256)); break;
                case 1: b.remove(pos, 1 + int(rng.bounded(8))); break;
                default: b.insert(pos, "0123456789\"-.e,{}[]:"[rng.bounded(20)]); break;
                }
            }
            common::Result<ImportedConfig> r = importLegacyConfig(b, ctx());
            if (r.ok()) {
                ++imported;
                // Every import is a valid schema-v3 config that 3A takes without repairing a single field.
                common::Result<config::Config> v3 = toConfigV3(r.value().config);
                QVERIFY2(v3.ok(), v3.ok() ? "" : v3.error().message.c_str());
                const QJsonObject mapped = mappedConfigToJson(r.value().config);
                const QJsonObject back = config::configToJson(v3.value());
                for (const QString& key : mapped.keys()) QVERIFY2(back.value(key) == mapped.value(key), qPrintable(key));
            } else {
                QVERIFY(codes.contains(r.error().code));
            }
        }
        QVERIFY(imported > 0);
    }

    // No part of the old PIN hash may reach the mapped config, the notices, or any error message.
    void pinHashNeverLeaves() {
        const QStringList pieces = hashPieces();
        QCOMPARE(pieces.size(), 2);
        QCOMPARE(pieces[0].size(), 32);
        QCOMPARE(pieces[1].size(), 128);
        const QByteArray input = readFile(kFixtures + QStringLiteral("/typical-v2.input.json"));
        common::Result<ImportedConfig> r = importLegacyConfig(input, ctx());
        QVERIFY(r.ok());
        common::Result<LegacyView> view = parseLegacyConfig(input);
        QVERIFY(view.value().settingsPinHashPresent);
        QString everything = show(mappedConfigToJson(r.value().config)) + show(noticesToJson(r.value().notices))
                             + show(legacyViewToJson(view.value()));
        // Errors of damaged variants that still contain the hash.
        for (const QByteArray& bad : {input.left(input.indexOf('$') + 20), input + "x", QByteArray("\xEF\xBB\xBF") + input}) {
            common::Result<ImportedConfig> e = importLegacyConfig(bad, ctx());
            QVERIFY(!e.ok());
            everything += QString::fromStdString(e.error().message);
        }
        QByteArray future = input;
        future.replace("\"schemaVersion\": 2", "\"schemaVersion\": 3");
        common::Result<ImportedConfig> f = importLegacyConfig(future, ctx());
        QVERIFY(!f.ok());
        everything += QString::fromStdString(f.error().message);
        for (const QString& p : pieces) {
            for (int i = 0; i + 16 <= p.size(); i += 8) {
                QVERIFY2(!everything.contains(p.mid(i, 16), Qt::CaseInsensitive), "a piece of the PIN hash leaked");
            }
        }
        bool pinNotice = false;
        for (const Notice& n : r.value().notices) pinNotice |= n.code == QLatin1String(kNoticePinDropped);
        QVERIFY(pinNotice);
    }

    // A PIN notice only when the old app had a PIN; none for a config without one.
    void noPinNoticeWithoutPin() {
        common::Result<ImportedConfig> r = importLegacyConfig(readFile(kFixtures + QStringLiteral("/defaults-v2.input.json")), ctx());
        QVERIFY(r.ok());
        for (const Notice& n : r.value().notices) QVERIFY(n.code != QLatin1String(kNoticePinDropped));
    }

    void cityIndexRejectsBadTables() {
        QVERIFY(!CityIndex::fromJson("").ok());
        QVERIFY(!CityIndex::fromJson("{\"schema\":\"mithnah-cities/2\",\"zones\":[],\"cities\":[]}").ok());
        QVERIFY(!CityIndex::fromJson("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"UTC\"],\"cities\":[[1,\"a\",null,\"XX\",1,2,1,0]]}").ok());
        common::Result<CityIndex> ok = CityIndex::fromJson(
            "{\"schema\":\"mithnah-cities/1\",\"zones\":[\"Pacific/Fiji\",\"Pacific/Tongatapu\"],"
            "\"cities\":[[1,\"West\",null,\"FJ\",-18,178,0,0],[2,\"East\",\"شرق\",\"TO\",-18,-175,1,0]]}");
        QVERIFY(ok.ok());
        // 179.5 E is 1.5 deg from West and 5.5 deg (across the antimeridian) from East.
        QCOMPARE(ok.value().nearest(-18, 179.5)->id, qint64(1));
        // -179.5 is 1.5 deg from 178 E? No: 2.5 deg; from -175 it is 4.5 deg. West wins across the antimeridian.
        QCOMPARE(ok.value().nearest(-18, -179.5)->id, qint64(1));
        QCOMPARE(ok.value().nearest(-18, -176)->displayName(), QStringLiteral("شرق"));
        QVERIFY(!ok.value().nearest(qQNaN(), 0));
    }
};

QTEST_APPLESS_MAIN(TestLegacyGolden)
#include "test_legacy_import_golden.moc"
