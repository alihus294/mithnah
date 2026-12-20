// The rotating logger: line format, levels, redaction on the way in, one event per line, rotation 5 x 1 MB (whole lines, newest kept,
// restart resumes), failure never propagates, Qt message routing, concurrent writers.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <thread>
#include <vector>

#include "common/civil_date.h"
#include "common/clock.h"
#include "log/logger.h"

using namespace mithnah;
using namespace mithnah::log;

Q_LOGGING_CATEGORY(lcTestLog, "mithnah.testlog")

namespace {

common::UtcMs utc(int y, int mo, int d, int h, int mi, int s, int ms = 0) {
    common::CivilDateTime t;
    t.date = common::CivilDate{y, mo, d};
    t.hour = h; t.minute = mi; t.second = s; t.millisecond = ms;
    return common::utcMsFromUtcFields(t);
}

QByteArray slurp(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArrayLiteral("<missing>");
    return f.readAll();
}

LoggerOptions opts(const QString& dir) {
    LoggerOptions o;
    o.directory = dir;
    return o;
}

}  // namespace

class TestLogLogger : public QObject {
    Q_OBJECT
private slots:
    void lineFormatIsExact() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 12, 12, 10, 11, 12, 345));
        Logger log(clock, opts(tmp.path() + QStringLiteral("/logs")));
        QVERIFY(log.open().ok());
        log.info(QStringLiteral("mithnah.config"), QStringLiteral("event=config.write result=ok bytes=1234"));
        clock.advanceMs(1000);
        log.warning(QStringLiteral("mithnah.prayer"), QStringLiteral("event=prayer.calc result=fail code=prayer.polar_latitude"));
        log.critical(QStringLiteral("mithnah.storage"), QStringLiteral("event=storage.corrupt"));
        QCOMPARE(slurp(log.currentFilePath()),
                 QByteArray("2026-12-12T10:11:12.345Z INFO  mithnah.config event=config.write result=ok bytes=1234\n"
                            "2026-12-12T10:11:13.345Z WARN  mithnah.prayer event=prayer.calc result=fail code=prayer.polar_latitude\n"
                            "2026-12-12T10:11:13.345Z CRIT  mithnah.storage event=storage.corrupt\n"));
    }

    void debugIsDroppedUnlessEnabled() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 1, 1, 0, 0, 0));
        Logger log(clock, opts(tmp.path()));
        QVERIFY(log.open().ok());
        log.debug(QStringLiteral("mithnah.x"), QStringLiteral("hidden"));
        log.setMinLevel(Level::Debug);
        log.debug(QStringLiteral("mithnah.x"), QStringLiteral("shown"));
        log.setMinLevel(Level::Warning);
        log.info(QStringLiteral("mithnah.x"), QStringLiteral("hidden too"));
        const QByteArray text = slurp(log.currentFilePath());
        QVERIFY(!text.contains("hidden"));
        QVERIFY(text.contains("DEBUG mithnah.x shown"));
    }

    void secretsAreRedactedBeforeTheyReachTheDisk() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 1, 1, 0, 0, 0));
        Logger log(clock, opts(tmp.path()));
        QVERIFY(log.open().ok());
        const QString token = QStringLiteral("q3J7vX0aB9kLmN2pR5sT8uW1yZ4cE6gH7iJ0kL3mN5o");
        const QString hex = QStringLiteral("9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08");
        log.info(QStringLiteral("mithnah.auth"),
                 QStringLiteral("pin=1234 pairCode=482913 token=%1 hash=%2 url=http://10.0.0.2:80/#p=%1").arg(token, hex));
        const QByteArray text = slurp(log.currentFilePath());
        const QByteArray hexBytes = hex.toUtf8();  // a named object: the pointer below must outlive the initializer list
        for (const char* secret : {"1234", "482913", "q3J7vX0aB9", hexBytes.constData()})
            QVERIFY2(!text.contains(secret), secret);
        QVERIFY(text.contains("[redacted"));
        QVERIFY(text.contains("pin="));  // the key stays so a reader sees what was logged
    }

    void messageCannotForgeASecondLine() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 1, 1, 0, 0, 0));
        Logger log(clock, opts(tmp.path()));
        QVERIFY(log.open().ok());
        log.info(QStringLiteral("mithnah.x"), QStringLiteral("a\nb\r\n2026-01-01T00:00:00.000Z CRIT mithnah.fake forged\tx\x01y\u2028z"));
        log.info(QStringLiteral("evil category\nCRIT"), QStringLiteral("second"));
        const QList<QByteArray> lines = slurp(log.currentFilePath()).split('\n');
        QCOMPARE(lines.size(), 3);  // two lines and the empty piece after the final newline
        QVERIFY(lines[0].startsWith("2026-01-01T00:00:00.000Z INFO  mithnah.x a\\nb\\r\\n2026"));
        QVERIFY(lines[1].contains("evil_category_CRIT second"));
    }

    void longMessageIsCutOnACharacterBoundary() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 1, 1, 0, 0, 0));
        Logger log(clock, opts(tmp.path()));
        QVERIFY(log.open().ok());
        log.info(QStringLiteral("mithnah.x"), QString(50000, QChar(0x0627)));  // Arabic alef: 2 bytes in UTF-8
        const QByteArray text = slurp(log.currentFilePath());
        QVERIFY(text.size() <= 8192);
        QVERIFY(text.endsWith(" ...[truncated]\n"));
        QVERIFY(QString::fromUtf8(text).count(QChar(0xFFFD)) == 0);
    }

    // ---- rotation ----

    // Lines "<stamp> INFO  mithnah.rot seq=N pad=xxxx": returns the seq numbers of one file, checking every line is whole.
    static QList<qint64> seqsOf(const QString& path, qint64* bytes) {
        const QByteArray all = slurp(path);
        *bytes = all.size();
        QList<qint64> seqs;
        static const QRegularExpression re(QStringLiteral("^\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d\\.\\d{3}Z INFO  mithnah\\.rot seq=(\\d+) pad=x+$"));
        if (!all.isEmpty() && !all.endsWith('\n')) {
            seqs << -1;  // torn last line
            return seqs;
        }
        const QList<QByteArray> lines = all.split('\n');
        for (int i = 0; i + 1 < lines.size(); ++i) {
            const auto m = re.match(QString::fromUtf8(lines[i]));
            if (!m.hasMatch()) {
                seqs << -1;
                continue;
            }
            seqs << m.captured(1).toLongLong();
        }
        return seqs;
    }

    void rotationKeepsFiveFilesOfAtMostOneMegabyte() {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + QStringLiteral("/logs");
        common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
        LoggerOptions o = opts(dir);  // defaults: 5 files x 1 MiB
        Logger log(clock, o);
        QVERIFY(log.open().ok());

        const QString pad(180, QLatin1Char('x'));
        const qint64 total = 40000;  // ~8 MB of lines: well past five files
        for (qint64 seq = 1; seq <= total; ++seq) {
            log.info(QStringLiteral("mithnah.rot"), QStringLiteral("seq=%1 pad=%2").arg(seq).arg(pad));
            if (seq % 1000 == 0) clock.advanceMs(1);
        }
        QCOMPARE(log.droppedLines(), qint64(0));

        // exactly 5 files, no sixth
        const QStringList names = QDir(dir).entryList(QDir::Files, QDir::Name);
        QCOMPARE(names, QStringList() << QStringLiteral("mithnah.1.log") << QStringLiteral("mithnah.2.log") << QStringLiteral("mithnah.3.log")
                                      << QStringLiteral("mithnah.4.log") << QStringLiteral("mithnah.log"));
        QCOMPARE(log.existingFiles().size(), 5);

        // newest file first: mithnah.log holds the newest lines, .4 the oldest kept
        qint64 sum = 0;
        qint64 expectedNext = -1;
        QList<qint64> oldestToNewest;
        for (int i = 4; i >= 0; --i) {
            qint64 bytes = 0;
            const QList<qint64> seqs = seqsOf(log.filePath(i), &bytes);
            QVERIFY2(!seqs.isEmpty(), qPrintable(log.filePath(i)));
            QVERIFY2(!seqs.contains(-1), qPrintable(QStringLiteral("torn or malformed line in ") + log.filePath(i)));
            QVERIFY2(bytes <= 1024 * 1024, qPrintable(QStringLiteral("%1 is %2 bytes").arg(log.filePath(i)).arg(bytes)));
            if (i != 0) QVERIFY2(bytes > 1024 * 1024 - 400, qPrintable(QStringLiteral("older file not full: %1 bytes").arg(bytes)));  // a line never spans files
            sum += bytes;
            for (qint64 s : seqs) {
                if (expectedNext >= 0) QCOMPARE(s, expectedNext);  // contiguous: nothing lost between files, nothing duplicated
                expectedNext = s + 1;
                oldestToNewest << s;
            }
        }
        QVERIFY(sum <= qint64(5) * 1024 * 1024);
        QCOMPARE(oldestToNewest.last(), total);   // the newest line is kept
        QVERIFY(oldestToNewest.first() > 1);      // the oldest lines were dropped
        QVERIFY(oldestToNewest.first() > total - 5 * 1024 * 1024 / 150);  // and only because of the size limit
        qInfo("rotation: %lld lines written, kept seq %lld..%lld in 5 files, %lld bytes total",
              static_cast<long long>(total), static_cast<long long>(oldestToNewest.first()), static_cast<long long>(oldestToNewest.last()),
              static_cast<long long>(sum));
    }

    void restartResumesTheExistingFile() {
        QTemporaryDir tmp;
        const QString dir = tmp.path();
        common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
        LoggerOptions o = opts(dir);
        o.maxFileBytes = 20000;
        o.fileCount = 3;
        const QString pad(100, QLatin1Char('x'));
        qint64 seq = 0;
        {
            Logger a(clock, o);
            QVERIFY(a.open().ok());
            for (int i = 0; i < 100; ++i) a.info(QStringLiteral("mithnah.rot"), QStringLiteral("seq=%1 pad=%2").arg(++seq).arg(pad));
        }
        QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/mithnah.1.log")));  // 100 lines of ~150 bytes did not fill 20000
        {
            Logger b(clock, o);
            QVERIFY(b.open().ok());
            for (int i = 0; i < 250; ++i) b.info(QStringLiteral("mithnah.rot"), QStringLiteral("seq=%1 pad=%2").arg(++seq).arg(pad));
            QCOMPARE(b.droppedLines(), qint64(0));
        }
        qint64 expected = -1;
        int files = 0;
        qint64 maxBytes = 0;
        for (int i = 2; i >= 0; --i) {
            const QString p = dir + (i == 0 ? QStringLiteral("/mithnah.log") : QStringLiteral("/mithnah.%1.log").arg(i));
            if (!QFileInfo::exists(p)) continue;
            ++files;
            qint64 bytes = 0;
            const QList<qint64> seqs = seqsOf(p, &bytes);
            QVERIFY(!seqs.contains(-1));
            maxBytes = qMax(maxBytes, bytes);
            for (qint64 s : seqs) {
                if (expected >= 0) QCOMPARE(s, expected);
                expected = s + 1;
            }
        }
        QCOMPARE(expected, seq + 1);
        QVERIFY(files >= 2);
        QVERIFY(maxBytes <= 20000);
    }

    void fileCountOneAndTwoWork() {
        for (int count : {1, 2}) {
            QTemporaryDir tmp;
            common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
            LoggerOptions o = opts(tmp.path());
            o.maxFileBytes = 2000;
            o.fileCount = count;
            Logger log(clock, o);
            QVERIFY(log.open().ok());
            for (int i = 1; i <= 200; ++i) log.info(QStringLiteral("mithnah.rot"), QStringLiteral("seq=%1 pad=%2").arg(i).arg(QString(50, QLatin1Char('x'))));
            QCOMPARE(QDir(tmp.path()).entryList(QDir::Files).size(), count);
            for (const QString& f : QDir(tmp.path()).entryList(QDir::Files)) QVERIFY(QFileInfo(tmp.path() + QLatin1Char('/') + f).size() <= 2000);
            QVERIFY(slurp(log.currentFilePath()).contains("seq=200 "));
        }
    }

    void aRotationThatCannotMoveTheCurrentFileStillStaysBounded() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
        LoggerOptions o = opts(tmp.path());
        o.maxFileBytes = 3000;
        o.fileCount = 2;
        // mithnah.1.log is a non-empty directory: it cannot be removed and nothing can be renamed onto it.
        QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("mithnah.1.log/inner")));
        Logger log(clock, o);
        QVERIFY(log.open().ok());
        for (int i = 1; i <= 300; ++i) log.info(QStringLiteral("mithnah.rot"), QStringLiteral("seq=%1 pad=%2").arg(i).arg(QString(50, QLatin1Char('x'))));
        QVERIFY(QFileInfo(log.currentFilePath()).size() <= 3000);
        QVERIFY(slurp(log.currentFilePath()).contains("seq=300 "));
        QCOMPARE(log.droppedLines(), qint64(0));
    }

    // ---- failure never propagates ----

    void anUnavailableDirectoryDropsLinesAndRecovers() {
        QTemporaryDir tmp;
        const QString blocker = tmp.path() + QStringLiteral("/blocker");
        { QFile f(blocker); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); }
        common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
        Logger log(clock, opts(blocker + QStringLiteral("/logs")));  // a directory below a regular file can never be created
        const common::Status st = log.open();
        QVERIFY(!st.ok());
        QCOMPARE(QString::fromStdString(st.error().code), QStringLiteral("log.open_failed"));
        for (int i = 0; i < 10; ++i) log.info(QStringLiteral("mithnah.x"), QStringLiteral("lost %1").arg(i));  // must not crash or block
        QVERIFY(log.droppedLines() >= 9);

        QVERIFY(QFile::remove(blocker));
        QVERIFY(QDir().mkpath(blocker));
        // reopen is retried only every 5 s of real time, whatever the PC's clock is set to meanwhile (ruling 621, B10)
        const common::UtcMs now = clock.nowUtc();
        for (const std::int64_t jump : {std::int64_t(0), -common::kMsPerDay, common::kMsPerDay}) {
            clock.setUtc(common::plusMs(now, jump));
            log.info(QStringLiteral("mithnah.x"), QStringLiteral("too early"));
            QVERIFY(!QFileInfo::exists(log.currentFilePath()));
        }
        clock.advanceMs(5001);
        log.info(QStringLiteral("mithnah.x"), QStringLiteral("back"));
        QVERIFY(slurp(log.currentFilePath()).contains("back"));
    }

    // ---- Qt message routing ----

    void qtMessagesGoToTheLogAndNotToTheConsole() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
        LoggerOptions o = opts(tmp.path());
        o.minLevel = Level::Debug;
        Logger log(clock, o);
        QVERIFY(log.open().ok());
        installQtMessageHandler(&log);
        qCWarning(lcTestLog) << "disk almost full pin=4321";
        qInfo("plain info line");
        qCritical("critical with token=abc123 inside");
        removeQtMessageHandler();
        const QByteArray text = slurp(log.currentFilePath());
        QVERIFY2(text.contains(" WARN  mithnah.testlog disk almost full pin=[redacted]"), text.constData());
        QVERIFY2(text.contains(" INFO  qt plain info line"), text.constData());
        QVERIFY2(text.contains(" CRIT  qt critical with token=[redacted] inside"), text.constData());
        QVERIFY(!text.contains("4321"));
        QVERIFY(!text.contains("abc123"));
    }

    // ---- concurrency ----

    void concurrentWritersProduceWholeLines() {
        QTemporaryDir tmp;
        common::FakeClock clock(utc(2026, 12, 12, 8, 0, 0));
        Logger log(clock, opts(tmp.path()));
        QVERIFY(log.open().ok());
        constexpr int kThreads = 4, kEach = 500;
        std::vector<std::thread> ts;
        for (int t = 0; t < kThreads; ++t)
            ts.emplace_back([&log, t] {
                for (int i = 0; i < kEach; ++i)
                    log.info(QStringLiteral("mithnah.thread"), QStringLiteral("t=%1 i=%2 pad=%3").arg(t).arg(i).arg(QString(30, QLatin1Char('y'))));
            });
        for (auto& th : ts) th.join();
        const QList<QByteArray> lines = slurp(log.currentFilePath()).split('\n');
        QCOMPARE(lines.size(), kThreads * kEach + 1);
        static const QRegularExpression re(QStringLiteral("^\\S+ INFO  mithnah\\.thread t=\\d i=\\d+ pad=y{30}$"));
        int seen[kThreads] = {};
        for (int i = 0; i + 1 < lines.size(); ++i) {
            const auto m = re.match(QString::fromUtf8(lines[i]));
            QVERIFY2(m.hasMatch(), lines[i].constData());
            ++seen[lines[i].at(lines[i].indexOf("t=") + 2) - '0'];
        }
        for (int t = 0; t < kThreads; ++t) QCOMPARE(seen[t], kEach);
    }
};

QTEST_APPLESS_MAIN(TestLogLogger)
#include "test_log_logger.moc"
