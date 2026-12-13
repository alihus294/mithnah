// "No secret leaves secrets.json" (work order 3B check; reviewer B's refuter pass). A full scenario runs every public operation of
// SecretsStore and SessionStore with every log category enabled; then every output that can reach the UI, a phone, a log, an export
// or a diagnostics bundle is serialized and searched for every secret in every encoding we could plausibly emit:
//   outputs: all log lines (qInstallMessageHandler), every signal payload (QSignalSpy on every signal), every PinResult and
//            Error (code + message), every DeviceInfo, and every file on the data disk that is NOT secrets.json or its storage
//            siblings (session.json ...);
//   secrets: the PINs, the PIN salt and hash, each device token (text and raw bytes), each token hash;
//   encodings: raw bytes, hex (both cases), base64, base64url (padded and not).
// The one designed exception is PairedDevice::token, returned once by addDevice() for the auth.paired reply; it is not an output
// here. The second test runs the same kind of scenario on a real temporary data folder with the 3A ConfigStore (config.json and
// backups), the 3D logger (Qt messages routed into rotating files) and the 3D diagnostics export to a "USB" folder, and searches
// every file that is not secrets.json or its storage siblings. There is no config export function yet (3A has none): when one
// lands it must be added here.
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QSignalSpy>

#include <algorithm>
#include <memory>

#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>

#include "common/clock.h"
#include "config/config_store.h"
#include "diagnostics/export.h"
#include "log/logger.h"
#include "security/secrets_store.h"
#include "session/session_store.h"
#include "storage/memory_file_ops.h"
#include "test_random.h"

using namespace mithnah;
using namespace mithnah::security;

namespace {

const QString kDir = QStringLiteral("/data");
const QString kSecrets = QStringLiteral("/data/secrets.json");
const QString kSession = QStringLiteral("/data/session.json");
constexpr std::int64_t kT0 = 1767225600000LL;
constexpr std::int64_t kMin = 60 * 1000;

QStringList g_log;

void captureLog(QtMsgType, const QMessageLogContext& ctx, const QString& msg) {
    g_log.append(QString::fromLatin1(ctx.category ? ctx.category : "default") + QLatin1Char(' ') + msg);
}

QList<QByteArray> encodings(const QByteArray& raw) {
    return {raw,
            raw.toHex(),
            raw.toHex().toUpper(),
            raw.toBase64(),
            raw.toBase64(QByteArray::OmitTrailingEquals),
            raw.toBase64(QByteArray::Base64UrlEncoding),
            raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)};
}

QString describe(const PinResult& r) {
    return QStringLiteral("outcome=%1 code=%2 retry=%3 left=%4")
        .arg(static_cast<int>(r.outcome))
        .arg(QString::fromStdString(r.code))
        .arg(r.retryAfterMs)
        .arg(r.attemptsLeft);
}

QString describe(const DeviceInfo& d) {
    return QStringLiteral("id=%1 name=%2 created=%3 seen=%4").arg(d.id, d.name).arg(d.createdAtUtcMs).arg(d.lastSeenUtcMs);
}

QString describe(const common::Error& e) { return QString::fromStdString(e.code + " " + e.message); }

/// Spies on every signal of `obj` (so a signal added later is covered without editing this test).
std::vector<std::unique_ptr<QSignalSpy>> spyAll(QObject* obj) {
    std::vector<std::unique_ptr<QSignalSpy>> spies;
    const QMetaObject* mo = obj->metaObject();
    for (int i = mo->methodOffset(); i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.methodType() != QMetaMethod::Signal) continue;
        const QByteArray signal = QByteArray("2") + m.methodSignature();  // SIGNAL() spelling
        spies.push_back(std::make_unique<QSignalSpy>(obj, signal.constData()));
    }
    return spies;
}

}  // namespace

class TestSecurityNoLeak : public QObject {
    Q_OBJECT
private slots:
    void noSecretInAnyOutput() {
        QLoggingCategory::setFilterRules(QStringLiteral("*.debug=true\n*.info=true"));
        g_log.clear();
        const QtMessageHandler previous = qInstallMessageHandler(captureLog);

        storage::MemoryFileOps fs;
        storage::DurableFiles df(fs);
        common::FakeClock clock{common::UtcMs{kT0}};
        test::SeededRandom rnd("leak");
        SecretsOptions opts;
        opts.pinIterations = 64;
        QStringList outputs;
        QList<QByteArray> secrets;
        const QStringList pins = {QStringLiteral("60418275"), QStringLiteral("51203968"), QStringLiteral("80736142"),
                                  QStringLiteral("29384756")};
        QStringList tokens;
        QList<QByteArray> pinMaterial;  // salt and hash of every PIN ever stored

        auto harvestPinMaterial = [&]() {
            const QJsonObject pin = QJsonDocument::fromJson(fs.readAll(kSecrets).value()).object().value(QStringLiteral("pin")).toObject();
            if (pin.isEmpty()) return;
            pinMaterial.append(QByteArray::fromBase64(pin.value(QStringLiteral("salt")).toString().toLatin1()));
            pinMaterial.append(QByteArray::fromBase64(pin.value(QStringLiteral("hash")).toString().toLatin1()));
        };

        {
            SecretsStore store(df, kSecrets, clock, rnd, opts);
            auto spies = spyAll(&store);
            QVERIFY(spies.size() >= 3);
            store.load();
            session::SessionStore sessions(df, kSession, clock);

            outputs << describe(store.setPin(pins[0], QString()));
            harvestPinMaterial();
            for (int i = 0; i < 6; ++i) {  // wrong PINs up to and into the lockout
                outputs << describe(store.authorize(pins[1]));
                clock.advanceMs(1000);
            }
            outputs << describe(store.authorize(pins[0]));  // locked
            clock.advanceMs(16 * kMin);
            outputs << describe(store.setPin(pins[2], pins[1]));  // wrong current
            outputs << describe(store.setPin(pins[2], pins[0]));
            harvestPinMaterial();
            outputs << describe(store.clearPin(pins[0]));  // wrong (old) PIN
            outputs << describe(store.clearPin(pins[2]));
            outputs << describe(store.setPin(pins[3], QString()));
            harvestPinMaterial();
            outputs << QString::number(static_cast<int>(store.pinState())) << QString::number(store.pinLockedForMs());
            {  // the check in two halves: wrong, busy, stale, granted
                PinCheckStart a = store.beginPinCheck();
                QVERIFY(a.job.has_value());
                outputs << describe(*store.beginPinCheck().immediate);
                outputs << describe(store.finishPinCheck(*a.job, pinMatches(pins[1], a.job->hash)));
                outputs << describe(store.finishPinCheck(*a.job, true));
                a = store.beginPinCheck();
                QVERIFY(store.finishPinCheck(*a.job, pinMatches(pins[3], a.job->hash)).granted());
                outputs << QString::fromStdString(store.unavailableCode());
            }
            {  // a change and a clear in two halves (ruling 108): wrong current, busy, stale, granted
                PinChangeStart c = store.beginSetPin(pins[0]);
                QVERIFY(c.job.has_value());
                outputs << describe(*store.beginClearPin().immediate);
                const common::Result<PinHash> h = makePinHash(pins[0], c.job->salt, c.job->iterations);
                outputs << describe(store.commitPin(*c.job, pinMatches(pins[1], *c.job->current), h));
                outputs << describe(store.commitPin(*c.job, true, h));
                c = store.beginSetPin(pins[0]);
                QVERIFY(store.commitPin(*c.job, pinMatches(pins[3], *c.job->current), makePinHash(pins[0], c.job->salt, c.job->iterations)).granted());
                harvestPinMaterial();
                c = store.beginClearPin();
                outputs << describe(store.commitClearPin(*c.job, pinMatches(pins[0], *c.job->current)));
                outputs << describe(store.setPin(pins[3], QString()));
                harvestPinMaterial();
            }

            for (int i = 0; i < 3; ++i) {
                auto p = store.addDevice(QStringLiteral("هاتف %1").arg(i));
                QVERIFY(p.ok());
                tokens << p.value().token;
                outputs << describe(p.value().info);
                sessions.record(QStringLiteral("deck-%1").arg(i), i);
                clock.advanceMs(500);
            }
            for (const QString& t : tokens) {
                auto who = store.resumeDevice(t);
                QVERIFY(who.ok());
                outputs << describe(who.value());
            }
            outputs << describe(store.resumeDevice(tokens[0].left(42) + QLatin1Char('A')).error());
            outputs << describe(store.resumeDevice(QStringLiteral("garbage")).error());
            outputs << describe(store.addDevice(QString()).error());
            for (const DeviceInfo& d : store.devices()) outputs << describe(d);
            QVERIFY(store.revokeDevice(store.devices().at(1).id).ok());
            outputs << describe(store.revokeDevice(QStringLiteral("d_0000000000000000")).error());
            clock.advanceMs(91LL * 24 * 60 * kMin);
            for (int i = 0; i <= kMaxDevices; ++i) {  // the last ones evict
                auto p = store.addDevice(QStringLiteral("هاتف جديد"));
                QVERIFY(p.ok());
                tokens << p.value().token;
                outputs << describe(p.value().info);
                if (p.value().evicted) outputs << describe(*p.value().evicted);
            }
            sessions.flush();
            sessions.resume([](const QString&) { return std::optional<int>(10); });

            for (const auto& spy : spies) {
                for (const QList<QVariant>& args : *spy) {
                    for (const QVariant& a : args) outputs << a.toString();
                }
            }
            QVERIFY(spies.size() >= 3);
        }
        // Failure paths log too: a corrupt secrets file and a failed write.
        {
            storage::MemoryFileOps bad;
            bad.putDurable(kSecrets, QByteArray("{\"schema\":1,\"pin\":"));
            storage::DurableFiles bdf(bad);
            SecretsStore broken(bdf, kSecrets, clock, rnd, opts);
            outputs << describe(broken.load().error());
            outputs << describe(broken.authorize(pins[3]));
        }

        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());

        // Secrets, after the fact (salts and hashes are random).
        for (const QString& p : pins) secrets << p.toUtf8();
        for (const QByteArray& m : pinMaterial) secrets << encodings(m);
        for (const QString& t : tokens) {
            secrets << t.toLatin1();
            const QByteArray raw = *decodeDeviceToken(t);
            secrets << encodings(raw);
            secrets << encodings(deviceTokenHash(raw));
        }
        QVERIFY(pinMaterial.size() == 10);  // five PINs stored, two of them through the halves of ruling 108
        QCOMPARE(tokens.size(), 3 + kMaxDevices + 1);

        // Files that are not secrets.json (or its own temp/last-good/aside copies).
        QList<QByteArray> files;
        for (const QString& path : fs.paths()) {
            if (path.startsWith(kSecrets)) continue;
            files << fs.readAll(path).value();
            outputs << path;
        }
        QVERIFY(!files.isEmpty());  // session.json at least

        QVERIFY(g_log.size() >= 10);
        QByteArray haystack;
        for (const QString& line : g_log) haystack += line.toUtf8() + '\n';
        for (const QString& o : outputs) haystack += o.toUtf8() + '\n';
        for (const QByteArray& f : files) haystack += f + '\n';

        int checked = 0;
        for (const QByteArray& s : secrets) {
            QVERIFY(s.size() >= 8);
            ++checked;
            QVERIFY2(!haystack.contains(s), qPrintable(QStringLiteral("secret leaked: ") + QString::fromLatin1(s.toHex())));
        }
        // secrets.json itself never holds a PIN or a device token in clear (only salted/plain hashes).
        for (const QString& path : fs.paths()) {
            if (!path.startsWith(kSecrets)) continue;
            const QByteArray bytes = fs.readAll(path).value();
            for (const QString& p : pins) QVERIFY2(!bytes.contains(p.toUtf8()), qPrintable(path));
            for (const QString& t : tokens) {
                QVERIFY2(!bytes.contains(t.toLatin1()), qPrintable(path));
                for (const QByteArray& e : encodings(*decodeDeviceToken(t))) QVERIFY2(!bytes.contains(e), qPrintable(path));
            }
        }
        qInfo("event=no_leak secrets=%d log_lines=%d outputs=%d files=%d", checked, g_log.size(), outputs.size(), files.size());
    }

    void noSecretOnDiskWithConfigLogsAndDiagnostics() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString data = tmp.path() + QStringLiteral("/data");
        const QString usb = tmp.path() + QStringLiteral("/usb");
        QVERIFY(QDir().mkpath(data) && QDir().mkpath(usb));
        const QString secretsPath = data + QStringLiteral("/secrets.json");

        common::FakeClock clock{common::UtcMs{kT0}, 3 * 3600};
        log::LoggerOptions lo;
        lo.directory = data + QStringLiteral("/logs");
        lo.minLevel = log::Level::Debug;
        log::Logger logger(clock, lo);
        QVERIFY(logger.open().ok());
        QLoggingCategory::setFilterRules(QStringLiteral("*.debug=true\n*.info=true"));
        log::installQtMessageHandler(&logger);

        storage::DurableFiles df(storage::platformFileOps());
        test::SeededRandom rnd("disk");
        SecretsOptions opts;
        opts.pinIterations = 64;
        const QStringList pins = {QStringLiteral("60418275"), QStringLiteral("51203968"), QStringLiteral("80736142")};
        QStringList tokens;
        QList<QByteArray> pinMaterial;
        QStringList outputs;
        {
            config::ConfigStore cfg(df, data, clock);
            cfg.load();
            QSignalSpy cfgSpy(&cfg, &config::ConfigStore::changed);
            SecretsStore store(df, secretsPath, clock, rnd, opts);
            auto spies = spyAll(&store);
            store.load();
            session::SessionStore sessions(df, data + QStringLiteral("/session.json"), clock);

            outputs << describe(store.setPin(pins[0], QString()));
            for (int i = 0; i < 6; ++i) outputs << describe(store.authorize(pins[1]));
            clock.advanceMs(16 * kMin);
            outputs << describe(store.setPin(pins[2], pins[0]));
            for (const QString& path : QDir(data).entryList(QDir::Files)) {
                if (!path.startsWith(QStringLiteral("secrets.json"))) continue;
                QFile f(data + QLatin1Char('/') + path);
                QVERIFY(f.open(QIODevice::ReadOnly));
                const QJsonObject pin = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("pin")).toObject();
                pinMaterial << QByteArray::fromBase64(pin.value(QStringLiteral("salt")).toString().toLatin1())
                            << QByteArray::fromBase64(pin.value(QStringLiteral("hash")).toString().toLatin1());
            }
            for (int i = 0; i < 3; ++i) {
                auto p = store.addDevice(QStringLiteral("هاتف %1").arg(i));
                QVERIFY(p.ok());
                tokens << p.value().token;
                QVERIFY(store.resumeDevice(p.value().token).ok());
                clock.advanceMs(1);  // devices() is sorted by the time of pairing
            }
            QVERIFY(store.revokeDevice(store.devices().at(0).id).ok());
            outputs << describe(store.resumeDevice(tokens[0]).error());
            QVERIFY(cfg.update([](config::Config& c) { c.mosqueName = QStringLiteral("مسجد الاختبار"); }).ok());
            QVERIFY(cfg.update([](config::Config& c) { c.imamName = QStringLiteral("الشيخ"); }).ok());
            sessions.record(QStringLiteral("kumayl"), 3);
            sessions.flush();
            for (const auto& spy : spies) {
                for (const QList<QVariant>& args : *spy) {
                    for (const QVariant& a : args) outputs << a.toString();
                }
            }
            for (const QList<QVariant>& args : cfgSpy) {
                const auto change = args.at(0).value<config::ConfigChange>();
                outputs << config::summarizeChangesAr(change.fields);
            }
            QCOMPARE(cfgSpy.count(), 2);
        }
        diagnostics::DiagnosticsRequest req;
        req.destinationDir = usb;
        req.logDir = lo.directory;
        req.configPath = data + QStringLiteral("/config.json");
        req.appVersion = QStringLiteral("test");
        req.appRevision = QStringLiteral("test");
        const auto exported = diagnostics::exportDiagnostics(req, clock);
        log::removeQtMessageHandler();
        logger.close();
        QLoggingCategory::setFilterRules(QString());
        QVERIFY(exported.ok());

        QList<QByteArray> secrets;
        for (const QString& p : pins) secrets << p.toUtf8();
        for (const QByteArray& m : pinMaterial) secrets << encodings(m);
        for (const QString& t : tokens) {
            const QByteArray raw = *decodeDeviceToken(t);
            secrets << t.toLatin1() << encodings(raw) << encodings(deviceTokenHash(raw));
        }
        QVERIFY(pinMaterial.size() >= 2);

        // Every file in the data folder and on the "USB stick", except secrets.json and its own storage siblings.
        QByteArray haystack;
        QStringList seen;
        QDirIterator it(tmp.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (QFileInfo(path).fileName().startsWith(QStringLiteral("secrets.json"))) continue;
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            haystack += f.readAll() + '\n';
            seen << QDir(tmp.path()).relativeFilePath(path);
        }
        for (const QString& o : outputs) haystack += o.toUtf8() + '\n';
        const bool hasLog = std::any_of(seen.begin(), seen.end(), [](const QString& p) { return p.startsWith(QLatin1String("data/logs/")); });
        const bool hasExportedLog = std::any_of(seen.begin(), seen.end(), [](const QString& p) { return p.startsWith(QLatin1String("usb/")) && p.contains(QLatin1String("/logs/")); });
        QVERIFY2(hasLog && hasExportedLog && seen.contains(QStringLiteral("data/config.json")), qPrintable(seen.join(QLatin1Char(' '))));
        QVERIFY2(haystack.contains("event=device.paired"), "the security log lines must have reached the log files");
        for (const QByteArray& s : secrets) {
            QVERIFY2(!haystack.contains(s), qPrintable(QStringLiteral("secret leaked: ") + QString::fromLatin1(s.toHex())));
        }
        qInfo("event=no_leak_disk secrets=%d files=%d outputs=%d", int(secrets.size()), int(seen.size()), int(outputs.size()));
    }
};

QTEST_APPLESS_MAIN(TestSecurityNoLeak)
#include "test_security_no_leak.moc"
