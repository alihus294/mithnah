// Diagnostics export: a plain folder with redacted logs, a config without sensitive keys, system.txt and README.txt, and NOTHING else,
// whatever sits next to the config file (secrets.json and its .last-good/.tmp/.corrupt-N siblings, session, backups, logo).
#include <QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "common/civil_date.h"
#include "common/clock.h"
#include "diagnostics/export.h"
#include "errors/catalogue.h"

using namespace mithnah;
using namespace mithnah::diagnostics;

namespace {

const char kToken[] = "q3J7vX0aB9kLmN2pR5sT8uW1yZ4cE6gH7iJ0kL3mN5o";
const char kHex[] = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
const char kPin[] = "7391";

void spit(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
    f.write(bytes);
}

QByteArray slurp(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArrayLiteral("<missing>");
    return f.readAll();
}

QStringList allFiles(const QString& root) {
    QStringList out;
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) out << QDir(root).relativeFilePath(it.next());
    out.sort();
    return out;
}

common::UtcMs utc(int y, int mo, int d, int h, int mi, int s) {
    common::CivilDateTime t;
    t.date = common::CivilDate{y, mo, d};
    t.hour = h; t.minute = mi; t.second = s;
    return common::utcMsFromUtcFields(t);
}

}  // namespace

class TestDiagnosticsExport : public QObject {
    Q_OBJECT

    struct Fixture {
        QTemporaryDir tmp;
        QString data() const { return tmp.path() + QStringLiteral("/data"); }
        QString logs() const { return data() + QStringLiteral("/logs"); }
        QString config() const { return data() + QStringLiteral("/config.json"); }
        QString usb() const { return tmp.path() + QStringLiteral("/usb"); }
        DiagnosticsRequest request() const {
            DiagnosticsRequest r;
            r.destinationDir = usb();
            r.logDir = logs();
            r.configPath = config();
            r.appVersion = QStringLiteral("0.3.0");
            r.appRevision = QStringLiteral("0123456789ab");
            return r;
        }
        void populate() {
            QDir().mkpath(usb());
            spit(logs() + QStringLiteral("/mithnah.log"),
                 QByteArray("2026-12-12T10:00:00.000Z INFO  mithnah.auth ok pin=") + kPin + "\n" +
                     "2026-12-12T10:00:01.000Z INFO  mithnah.auth tok " + kToken + " hash " + kHex + "\n");
            spit(logs() + QStringLiteral("/mithnah.1.log"), "2026-12-11T10:00:00.000Z INFO  mithnah.x older\n");
            spit(logs() + QStringLiteral("/notes.txt"), "not a log, must not be copied");
            spit(config(), QByteArray("{\"schemaVersion\":3,\"mosqueName\":\"Test Mosque\",\"lat\":33.3152,"
                                      "\"settingsPinHash\":\"") + kHex + "\",\"nested\":{\"deviceToken\":\"" + kToken +
                                      "\",\"keep\":\"x\",\"note\":\"pin " + kPin + " here\"},\"list\":[{\"pin\":\"" + kPin + "\",\"a\":1}]}");
            // neighbours of the config file that must never be read or copied
            for (const char* name : {"secrets.json", "secrets.json.last-good", "secrets.json.tmp", "secrets.json.corrupt-1", "session.json",
                                     "config.json.last-good", "config.json.tmp", "config.json.corrupt-1", "logo.png", "custom-content.json"})
                spit(data() + QLatin1Char('/') + QLatin1String(name), QByteArray("SECRET-NEIGHBOUR ") + kToken);
            spit(data() + QStringLiteral("/backups/config-2026-12-11.json"), QByteArray("SECRET-NEIGHBOUR ") + kToken);
        }
    };

private slots:
    void exportsRedactedLogsSanitisedConfigAndNothingElse() {
        Fixture fx;
        fx.populate();
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9), 10800);  // wall time 10:05:09
        const auto r = exportDiagnostics(fx.request(), clock);
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().code.c_str());
        const DiagnosticsResult res = r.value();
        QCOMPARE(QFileInfo(res.folder).fileName(), QStringLiteral("mithnah-diagnostics-20261212-100509"));
        QCOMPARE(allFiles(fx.usb()), (QStringList{QStringLiteral("mithnah-diagnostics-20261212-100509/README.txt"),
                                                  QStringLiteral("mithnah-diagnostics-20261212-100509/config.json"),
                                                  QStringLiteral("mithnah-diagnostics-20261212-100509/logs/mithnah.1.log"),
                                                  QStringLiteral("mithnah-diagnostics-20261212-100509/logs/mithnah.log"),
                                                  QStringLiteral("mithnah-diagnostics-20261212-100509/system.txt")}));

        // No secret byte anywhere in what was written, and none of the neighbours' content.
        QDirIterator it(fx.usb(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            const QByteArray b = slurp(p);
            for (const char* secret : {kToken, kHex, kPin, "SECRET-NEIGHBOUR", "settingsPinHash", "deviceToken"})
                QVERIFY2(!b.contains(secret), qPrintable(p + QStringLiteral(" contains ") + QString::fromLatin1(secret)));
        }
        const QByteArray log0 = slurp(res.folder + QStringLiteral("/logs/mithnah.log"));
        QVERIFY(log0.contains("pin=[redacted]"));
        QVERIFY(log0.contains("INFO  mithnah.auth"));  // the rest of the line survives
        QVERIFY(slurp(res.folder + QStringLiteral("/logs/mithnah.1.log")).contains("older"));

        const QJsonObject cfg = QJsonDocument::fromJson(slurp(res.folder + QStringLiteral("/config.json"))).object();
        QCOMPARE(cfg.value(QStringLiteral("mosqueName")).toString(), QStringLiteral("Test Mosque"));
        QCOMPARE(cfg.value(QStringLiteral("lat")).toDouble(), 33.3152);
        QVERIFY(!cfg.contains(QStringLiteral("settingsPinHash")));
        QVERIFY(!cfg.value(QStringLiteral("nested")).toObject().contains(QStringLiteral("deviceToken")));
        QCOMPARE(cfg.value(QStringLiteral("nested")).toObject().value(QStringLiteral("keep")).toString(), QStringLiteral("x"));
        QVERIFY(cfg.value(QStringLiteral("nested")).toObject().value(QStringLiteral("note")).toString().contains(QStringLiteral("[redacted]")));
        const QJsonObject item = cfg.value(QStringLiteral("list")).toArray().at(0).toObject();
        QVERIFY(!item.contains(QStringLiteral("pin")));
        QCOMPARE(item.value(QStringLiteral("a")).toInt(), 1);

        const QByteArray sys = slurp(res.folder + QStringLiteral("/system.txt"));
        QVERIFY(sys.contains("app_version=0.3.0"));
        QVERIFY(sys.contains("app_revision=0123456789ab"));
        QVERIFY(sys.contains("exported_at_wall=2026-12-12T10:05:09"));
        QVERIFY(sys.contains("os_offset_seconds=10800"));
        QVERIFY(sys.contains("log_files=2"));
        QVERIFY(slurp(res.folder + QStringLiteral("/README.txt")).contains("Give it to support"));
        // ruling 155: the PIN has one name for the operator
        QVERIFY(QString::fromUtf8(slurp(res.folder + QStringLiteral("/README.txt"))).contains(QStringLiteral("الرقم السري")));
        QVERIFY(!QString::fromUtf8(slurp(res.folder + QStringLiteral("/README.txt"))).contains(QStringLiteral("الرمز السري")));
    }

    void secondExportInTheSameSecondGetsASuffix() {
        Fixture fx;
        fx.populate();
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9));
        const auto a = exportDiagnostics(fx.request(), clock);
        const auto b = exportDiagnostics(fx.request(), clock);
        QVERIFY(a.ok() && b.ok());
        QVERIFY(a.value().folder != b.value().folder);
        QVERIFY(QFileInfo(b.value().folder).fileName().endsWith(QStringLiteral("-2")));
        QVERIFY(QFileInfo(a.value().folder + QStringLiteral("/config.json")).exists());  // the first one is untouched
    }

    void aCorruptConfigIsExportedAsRedactedTextOnly() {
        Fixture fx;
        fx.populate();
        spit(fx.config(), QByteArray("{\"settingsPinHash\":\"") + kHex + "\",\"pin\": \"" + kPin + "\", \"x\": [1,2,");  // torn JSON
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9));
        const auto r = exportDiagnostics(fx.request(), clock);
        QVERIFY(r.ok());
        QVERIFY(!QFileInfo(r.value().folder + QStringLiteral("/config.json")).exists());
        const QByteArray t = slurp(r.value().folder + QStringLiteral("/config-unreadable.txt"));
        QVERIFY(!t.isEmpty());
        QVERIFY(!t.contains(kHex) && !t.contains(kPin));
        QVERIFY(!r.value().notes.isEmpty());
    }

    void binaryGarbageConfigDoesNotLeakOrCrash() {
        Fixture fx;
        fx.populate();
        QByteArray junk;
        for (int i = 0; i < 5000; ++i) junk.append(char(i * 37));
        junk += QByteArray(" token=") + kToken;
        spit(fx.config(), junk);
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9));
        const auto r = exportDiagnostics(fx.request(), clock);
        QVERIFY(r.ok());
        QVERIFY(!slurp(r.value().folder + QStringLiteral("/config-unreadable.txt")).contains(kToken));
    }

    void missingLogsAndConfigStillProduceAFolder() {
        Fixture fx;
        QDir().mkpath(fx.usb());
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9));
        const auto r = exportDiagnostics(fx.request(), clock);
        QVERIFY(r.ok());
        QCOMPARE(allFiles(r.value().folder), (QStringList{QStringLiteral("README.txt"), QStringLiteral("system.txt")}));
        QVERIFY(slurp(r.value().folder + QStringLiteral("/system.txt")).contains("note=no config file"));
    }

    void missingDestinationIsAFriendlyError() {
        Fixture fx;
        fx.populate();
        DiagnosticsRequest req = fx.request();
        req.destinationDir = fx.tmp.path() + QStringLiteral("/no-such-usb");
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9));
        const auto r = exportDiagnostics(req, clock);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QStringLiteral("diagnostics.destination_unavailable"));
        QVERIFY(errors::hasEntry(r.error().code));
        req.destinationDir.clear();
        QVERIFY(!exportDiagnostics(req, clock).ok());
        QVERIFY(!QDir(fx.tmp.path() + QStringLiteral("/no-such-usb")).exists());  // nothing was created
    }

    void noFreeFolderNameLeftIsADestinationError() {
        Fixture fx;
        fx.populate();
        common::FakeClock clock(utc(2026, 12, 12, 7, 5, 9));
        const QString folder = fx.usb() + QStringLiteral("/mithnah-diagnostics-20261212-070509");
        QVERIFY(QDir().mkpath(folder));
        for (int n = 2; n <= 100; ++n) QVERIFY(QDir().mkpath(folder + QStringLiteral("-") + QString::number(n)));
        const auto r = exportDiagnostics(fx.request(), clock);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QStringLiteral("diagnostics.destination_unavailable"));
    }

    void everyCodeThisModuleReturnsHasACatalogueEntry() {
        for (const char* c : {"diagnostics.destination_unavailable", "diagnostics.write_failed", "log.open_failed"})
            QVERIFY2(errors::hasEntry(c), c);
    }
};

QTEST_APPLESS_MAIN(TestDiagnosticsExport)
#include "test_diagnostics_export.moc"
