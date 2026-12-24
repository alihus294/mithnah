// time.json (core/time/file_time_store.h) with the real TimeSource: the last-seen stamp reaches the disk only through flush(), corrections
// at once; a dead clock battery warns and breaks nothing; damaged, newer, locked files.
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtTest>

#include "common/clock.h"
#include "storage/memory_file_ops.h"
#include "time/build_time.h"
#include "time/file_time_store.h"
#include "time/time_source.h"

using namespace mithnah;
using namespace mithnah::time;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {
const QString kPath = QStringLiteral("/data/time.json");
const QString kLastGood = kPath + QStringLiteral(".last-good");
constexpr std::int64_t kT0 = 1797000000000LL;
constexpr common::UtcMs kBuild{1796000000000LL};

/// What a lost correction looks like: with the bit every screen already knows.
constexpr unsigned kDoubt = unsigned(kTimeWarningCorrectionUnconfirmed) | unsigned(kTimeWarningBeforeLastSeen);

/// As 1.0.0-1.0.2 wrote it.
QByteArray oldJson(std::int64_t correction, std::int64_t seen = kT0 - 1000) {
    return "{\"schema\":1,\"lastSeenUtcMs\":" + QByteArray::number(qlonglong(seen)) + ",\"correctionMs\":" + QByteArray::number(qlonglong(correction)) + "}";
}
/// With the tie (ruling 597), both zones the same: a correction is a tied time, 0 is plain.
QByteArray timeJson(std::int64_t correction, std::int64_t seen = kT0 - 1000) {
    const QByteArray json = oldJson(correction, seen);
    return json.left(json.size() - 1) + ",\"utcOffsetMs\":" + (correction ? QByteArray::number(qlonglong(correction)) : QByteArray("null")) + ",\"zoneDiffMs\":0}";
}
SavedTime tied(std::int64_t ms, bool perRun = false) {
    SavedTime s;
    s.correctionMs = ms;
    s.tiedMs = ms;
    s.zoneDiffMs = 0;
    s.perRun = perRun;
    return s;
}
/// A tied time confirmed without moving the stamp.
common::Status confirm(FileTimeStore& store, std::int64_t ms) { return store.confirmTime(tied(ms), store.lastSeen().value_or(common::UtcMs{kT0})); }
const QByteArray kNewer = "{\"schema\":2,\"x\":1}";

struct Rig {
    MemoryFileOps fs;
    storage::DurableFiles df{fs};
    common::FakeClock clock{common::UtcMs{kT0}, 10800};
    Zone zone() { return loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad")).value(); }
};

/// What the time store logs while this lives, as "<type> <text>" with the type's number in Qt. It takes the place of QtTest's handler meanwhile.
class TimeLog {
public:
    TimeLog() {
        lines().clear();
        before_ = qInstallMessageHandler(&TimeLog::take);
    }
    ~TimeLog() { qInstallMessageHandler(before_); }
    TimeLog(const TimeLog&) = delete;
    TimeLog& operator=(const TimeLog&) = delete;
    static QStringList& lines() {
        static QStringList all;
        return all;
    }

private:
    static void take(QtMsgType type, const QMessageLogContext& context, const QString& text) {
        if (QByteArray(context.category) == QByteArray("mithnah.time")) lines().append(QString::number(int(type)) + QStringLiteral(" ") + text);
    }
    QtMessageHandler before_ = nullptr;
};
}  // namespace

class TestIntTimeStore : public QObject {
    Q_OBJECT
private slots:
    void readingWritesNothingUntilFlush() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        for (int i = 0; i < 6; ++i) {
            source.read();
            r.clock.advanceMs(11 * 60 * 1000);
        }
        QVERIFY(!r.fs.exists(kPath));
        QVERIFY(store.dirty());
        QVERIFY(store.flush().ok());
        QVERIFY(!store.dirty());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.lastSeen()->ms, kT0 + 5 * 11 * 60 * 1000);
        r.fs.resetCounters();
        QVERIFY(next.flush().ok());
        QCOMPARE(r.fs.steps(), 0);   // nothing new: the disk stays asleep
    }

    void aDeadBatteryAfterARestartWarnsAndKeepsTheStamp() {
        Rig r;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource(r.clock, r.zone(), kBuild, store).read();
            QVERIFY(store.flush().ok());
        }
        // between the build and the last-seen time: only the persisted stamp can tell that the clock is wrong
        r.clock.setUtc(common::UtcMs{kT0 - 5LL * 24 * 3600 * 1000});
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningBeforeLastSeen));
        QVERIFY(store.flush().ok());
        QCOMPARE(store.lastSeen()->ms, kT0);   // a suspect clock never moves it
        r.clock.setUtc(common::UtcMs{1230768000000LL});   // 2009, the BIOS date
        QVERIFY(source.read().warnings & kTimeWarningBeforeBuild);
        r.clock.setUtc(common::UtcMs{kT0 + 60000});       // the operator fixes the clock
        // the set to 2009 in this run is asked about once Windows is right again (M-J plan 2.4, row 7): «نعم» ends it
        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
        QVERIFY(source.acknowledgeClock().ok());
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
    }

    void aConfirmedCorrectionAndAnAcknowledgedClockAreWrittenAtOnce() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        source.read();
        const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 600000});
        QVERIFY(source.confirmProposal(p.id).ok());
        {
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.correctionMs(), std::int64_t(600000));
            QCOMPARE(next.lastSeen()->ms, kT0 + 600000);   // the stamp goes with it, in the same write (M-G5 Phase 1)
        }
        r.clock.advanceMs(60000);
        r.clock.setUtc(common::UtcMs{kT0 + 60000 - 3600000});   // Windows set an hour back: absorbed, the wall stays on the phone's time (M-J plan 2.4)
        QVERIFY(source.acknowledgeClock().ok());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.lastSeen()->ms, kT0 + 60000 + 600000);
        QCOMPARE(next.saved().tiedMs.value_or(0), std::int64_t(600000 + 3600000));
    }

    // ---- The tie (ruling 597): the file ----------------------------------------------------------------------------------------------

    void theFileHoldsTheTieAndWhatAnOlderAppAdds() {
        struct Case { int offset; bool phone; std::int64_t phoneOff; QByteArray correction, utcOffset, zoneDiff; };
        const std::int64_t h = 3600000;
        for (const Case& c : {Case{10800, false, 0, "0", "null", "0"},                 // plain
                              Case{0, false, 0, "0", "null", "-10800000"},            // plain, zones apart
                              Case{0, true, 0, "10800000", "0", "-10800000"},         // tied with 0
                              Case{18000, true, h, "-3600000", "3600000", "7200000"}}) {
            Rig r;
            r.clock.setOsOffsetSeconds(c.offset);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY((c.phone ? source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0 + c.phoneOff}).id) : source.acknowledgeClock()).ok());
            const QByteArray json = r.fs.readAll(kPath).value();
            QVERIFY2(json.contains("\"schema\":1"), json.constData());
            QVERIFY2(json.contains("\"correctionMs\":" + c.correction), json.constData());
            QVERIFY2(json.contains("\"utcOffsetMs\":" + c.utcOffset), json.constData());
            QVERIFY2(json.contains("\"zoneDiffMs\":" + c.zoneDiff), json.constData());
            // 1.0.0-1.0.2 show Windows' wall fields, read with the mosque's rules, plus correctionMs: the same time
            const std::int64_t fields = kT0 + (c.offset - 10800) * 1000LL;
            QCOMPARE(fields + store.correctionMs(), source.read().utc.ms);
            FileTimeStore next(r.df, kPath);   // and it comes back as it was, without a question
            QVERIFY(next.load().ok());
            QVERIFY(!next.correctionUnconfirmed());
            QCOMPARE(next.saved().tiedMs.has_value(), c.phone);
            TimeSource after(r.clock, r.zone(), kBuild, next);
            QCOMPARE(after.read().utc.ms, source.read().utc.ms);
            r.clock.setOsOffsetSeconds(10800);   // only the plain one follows Windows' zone
            QCOMPARE(after.read().utc.ms, kT0 + c.phoneOff);
        }
    }

    // What 1.0.2 does with the file: it knows correctionMs only (file_time_store.cpp at v1.0.2 ignores the other keys) and adds it to Windows' wall fields,
    // read with the mosque's rules. After a rollback the wall must show the same time, also when a switch of summer time lies between Windows' date and
    // the true one.
    void anOlderAppShowsTheSameTimeAfterARollback() {
        const std::int64_t h = 3600000, day = 24 * h;
        const std::int64_t spring = 1806195600000LL;   // 2027-03-28 01:00 UTC
        struct Case { const char* name; const char* zone; std::int64_t right, windowsOff; int offset; };
        for (const Case& c : {Case{"London, Windows 2 days behind, the switch between", "Europe/London", spring + 35 * h, -2 * day, 0},
                              Case{"London, Windows 2 days ahead, the switch between", "Europe/London", spring - 12 * h, 2 * day, 3600},
                              Case{"London, Windows on +3, the switch between", "Europe/London", spring + h, -3 * h, 10800},
                              Case{"London, right zone, 5 minutes behind", "Europe/London", spring + 5 * h, -300000, 3600},
                              Case{"Baghdad, Windows on +0", "Asia/Baghdad", kT0, 0, 0}}) {
            const Zone mosque = loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QString::fromLatin1(c.zone)).value();
            Rig r;
            r.clock.setUtc(common::UtcMs{c.right + c.windowsOff});
            r.clock.setOsOffsetSeconds(c.offset);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, mosque, kBuild, store);
            QVERIFY2(source.confirmProposal(source.proposeFromPhone(common::UtcMs{c.right}).id).ok(), c.name);
            source.read();
            QJsonParseError parsed;
            const QJsonObject o = QJsonDocument::fromJson(r.fs.readAll(kPath).value(), &parsed).object();
            const std::int64_t by102 = mosque.fromWall(r.clock.read().wall).value().utc.ms + std::int64_t(o.value(QStringLiteral("correctionMs")).toDouble());
            QVERIFY2(by102 == c.right, qPrintable(QString::fromLatin1(c.name) + QStringLiteral(": ") + QString::number(qlonglong(by102 - c.right))));
            QCOMPARE(source.read().utc.ms, c.right);
            source.setZone(r.zone());   // the place is corrected while the switch lies between: both zones at Windows' own instant here too
            QCOMPARE(store.saved().zoneDiffMs.value_or(-1), std::int64_t(c.offset - 10800) * 1000);
        }
    }

    // The first difference of the zones, learned after an update from 1.0.2, is on the disk at once, in one write: a change of zone while the power is
    // off must have something to be compared with.
    void theFirstDifferenceIsOnTheDiskAtOnceAfterAnUpdate() {
        Rig r;
        r.clock.setOsOffsetSeconds(0);
        r.fs.putDurable(kPath, oldJson(0));
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            source.read();
            QVERIFY(r.fs.readAll(kPath).valueOr(QByteArray()).contains("\"zoneDiffMs\":-10800000"));
            r.fs.resetCounters();
            for (int i = 0; i < 100; ++i) source.read();
            QCOMPARE(r.fs.steps(), 0);
        }   // the power goes: no flush
        r.clock.setOsOffsetSeconds(10800);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QVERIFY(source.read().question == TimeQuestion::ZoneChanged);
    }

    // Ruling 783: the one write before the first frame (the first difference learned from a file of 1.0.2, and the write of a start that finds another difference)
    // over a disk that fails, refuses or is locked. The first reading does not wait for it and does not change: the wall shows what it read (the same as over a
    // healthy disk), the pauses are the one call's at most, the failure is in the log, the file is as it was, and the hourly flush tries again.
    void aWriteThatFailsAtTheFirstReadingDoesNotHoldTheFirstFrameBack() {
        for (const char* code : {storage::kErrNoSpace, storage::kErrIo, storage::kErrTransient}) {
            for (const bool changed : {false, true}) {   // a file of 1.0.2 / a file whose difference (0) is not the present one (Windows 3 h behind the mosque)
                const QByteArray file = changed ? timeJson(0) : oldJson(0);
                Rig sound;
                sound.clock.setOsOffsetSeconds(0);
                sound.fs.putDurable(kPath, file);
                FileTimeStore soundStore(sound.df, kPath);
                QVERIFY(soundStore.load().ok());
                TimeSource reference(sound.clock, sound.zone(), kBuild, soundStore);
                const TimeReading expected = reference.read();
                QVERIFY(sound.fs.readAll(kPath).value().contains("\"zoneDiffMs\":-10800000"));   // over a healthy disk the write is there: that is what fails below

                Rig r;
                r.clock.setOsOffsetSeconds(0);
                r.fs.putDurable(kPath, file);
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), code, 100000);
                r.fs.resetCounters();
                QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^event=time_store\\.write result=failed reason=") +
                                                                      QRegularExpression::escape(QString::fromLatin1(code)) + QStringLiteral(" ms=[0-9]+$")));
                const TimeReading shown = source.read();
                QCOMPARE(shown.utc.ms, expected.utc.ms);   // what the wall shows is what was read
                QVERIFY(shown.wall == expected.wall);
                QCOMPARE(shown.correctionMs, expected.correctionMs);
                QCOMPARE(shown.warnings, expected.warnings);
                QVERIFY(shown.question == expected.question);
                QCOMPARE(shown.lostAtRestart, expected.lostAtRestart);
                int waited = 0;
                for (const int ms : r.fs.pauses()) waited += ms;
                QVERIFY2(waited <= FileTimeStore::kMaxPauseMs, qPrintable(QString::number(waited)));   // it runs on the UI thread, before the frame
                QCOMPARE(r.fs.readAll(kPath).value(), file);   // nothing half written over it
                QVERIFY(store.dirty());
                r.fs.resetCounters();
                for (int i = 0; i < 100; ++i) QCOMPARE(source.read().utc.ms, expected.utc.ms);
                QCOMPARE(r.fs.steps(), 0);   // not tried again at every reading
                r.fs.clearFailures();
                QVERIFY(store.flush().ok());   // the hourly one does
                QVERIFY(r.fs.readAll(kPath).value().contains("\"zoneDiffMs\":-10800000"));
                QVERIFY(!store.dirty());
            }
        }
    }

    // Ruling 784: the write that a reading makes at once, the first frame waiting for it, says in the log how long it took. One line for each such write.
    // A warning, because the app's log keeps nothing below (AppRuntime's logLevel). The hourly flush and a confirmation say nothing when they succeed.
    void theWriteAtOnceSaysHowLongItTook() {
        const QString ms = QStringLiteral(" ms=[0-9]+$");
        const QString warning = QStringLiteral("^") + QString::number(int(QtWarningMsg)) + QStringLiteral(" event=time_store\\.write result=");
        const QRegularExpression ok(warning + QStringLiteral("ok") + ms);
        const QRegularExpression failed(warning + QStringLiteral("failed reason=") + QRegularExpression::escape(QString::fromLatin1(storage::kErrNoSpace)) + ms);
        for (const bool changed : {false, true}) {   // the first difference after an update / another one than the last run left
            for (const bool refused : {false, true}) {
                Rig r;
                r.fs.putDurable(kPath, changed ? oldJson(0).left(oldJson(0).size() - 1) + ",\"utcOffsetMs\":null,\"zoneDiffMs\":-10800000}" : oldJson(0));
                FileTimeStore store(r.df, kPath);
                TimeSource source(r.clock, r.zone(), kBuild, store);
                const TimeLog log;
                QVERIFY(store.load().ok());
                QCOMPARE(int(TimeLog::lines().size()), 0);
                if (refused) r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 100000);
                source.read();
                QCOMPARE(int(TimeLog::lines().size()), 1);
                const QString line = TimeLog::lines().at(0);
                QVERIFY2((refused ? failed : ok).match(line).hasMatch(), qPrintable(line));
                for (int i = 0; i < 3; ++i) {   // ordinary readings; the stamp moves once the time is confirmed
                    r.clock.advanceMs(11 * 60 * 1000);
                    source.read();
                }
                r.fs.clearFailures();
                QVERIFY(store.dirty() || changed);
                QVERIFY(store.flush().ok());   // the hourly one
                QVERIFY(source.acknowledgeClock().ok());
                r.clock.advanceMs(11 * 60 * 1000);
                source.read();
                QVERIFY(store.dirty());
                QVERIFY(store.flush().ok());
                QVERIFY(!store.dirty());
                QCOMPARE(int(TimeLog::lines().size()), 1);
            }
        }
    }

    // Ruling 784, the other side: an ordinary start (the file already holds the present difference) writes nothing at a reading and says nothing, and nor does a
    // start over a newer app's file, which is never written.
    void anOrdinaryStartAndANewerAppsFileLogNoWrite() {
        for (const bool newer : {false, true}) {
            Rig r;
            if (newer) r.clock.setOsOffsetSeconds(18000);
            r.fs.putDurable(kPath, newer ? kNewer : timeJson(0));
            FileTimeStore store(r.df, kPath);
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(store.load().ok());
            const TimeLog log;
            for (int i = 0; i < 3; ++i) source.read();
            if (newer) {   // a zone that changes while the app runs is the other thing written at once
                r.clock.setOsOffsetSeconds(0);
                source.read();
            }
            QVERIFY2(TimeLog::lines().isEmpty(), qPrintable(TimeLog::lines().join(QLatin1Char('\n'))));
            QCOMPARE(r.fs.readAll(kPath).value(), newer ? kNewer : timeJson(0));
        }
    }

    // A PC that has saved nothing yet stays untouched, whether its data folder exists and is empty or is not there: the first difference waits for the
    // flush, as the stamp does.
    void aFirstRunLeavesTheDataFolderAsItWas() {
        for (const bool folder : {true, false}) {
            Rig r;
            r.clock.setOsOffsetSeconds(0);
            if (folder) {   // there, and empty
                r.fs.putDurable(kPath, "x");
                QVERIFY(r.fs.remove(kPath).ok());
            }
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            r.fs.resetCounters();
            for (int i = 0; i < 100; ++i) source.read();
            QCOMPARE(r.fs.steps(), 0);   // not even a write that fails
            QVERIFY(!r.fs.exists(kPath));
            QVERIFY(store.dirty());
            if (!folder) continue;
            QVERIFY(store.flush().ok());
            QVERIFY(r.fs.readAll(kPath).valueOr(QByteArray()).contains("\"zoneDiffMs\":-10800000"));
        }
    }

    // Ruling 732: the same for a change of Windows' zone before anything was saved. The question is up in that run, and in the file with the flush.
    void aZoneChangeDuringAFirstRunIsWrittenWithItsQuestion() {
        Rig r;
        r.fs.putDurable(QStringLiteral("/data/config.json"), "{}");   // the first saved setting made the folder
        r.clock.setOsOffsetSeconds(0);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        r.fs.resetCounters();
        source.read();
        r.clock.setOsOffsetSeconds(10800);
        for (int i = 0; i < 100; ++i) QVERIFY(source.read().question == TimeQuestion::ZoneChanged);
        // ruling 732 as amended for 1.0.6: an open question is the first save; no flush() here, as after a power cut
        QVERIFY(r.fs.readAll(kPath).valueOr(QByteArray()).contains("\"unconfirmed\":true"));
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        TimeSource after(r.clock, r.zone(), kBuild, next);
        QVERIFY(after.read().question == TimeQuestion::ZoneChanged);
    }

    // A file that is damaged, or gone with its last-good left behind, is no first run: what is learned is written at once.
    void aDamagedOrLostFileIsNoFirstRun() {
        for (const bool damaged : {true, false}) {
            Rig r;
            r.clock.setOsOffsetSeconds(0);
            r.fs.putDurable(damaged ? kPath : kLastGood, damaged ? QByteArray("{") : oldJson(0));
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.correctionUnconfirmed());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            source.read();
            QVERIFY2(r.fs.readAll(kPath).valueOr(QByteArray()).contains("\"zoneDiffMs\":-10800000"), damaged ? "damaged" : "lost");
        }
    }

    // Correcting the mosque's place is on the disk at once too: the old difference, found after a power cut, would look like a change of Windows' zone.
    void aCorrectedPlaceIsOnTheDiskAtOnce() {
        for (const bool phone : {true, false}) {
            Rig r;
            const auto dubai = [] { return loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Dubai")).value(); };
            {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, dubai(), kBuild, store);
                if (phone) QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0 + 600000}).id).ok());
                else QVERIFY(source.acknowledgeClock().ok());
                QVERIFY(r.fs.readAll(kPath).value().contains("\"zoneDiffMs\":-3600000"));
                source.setZone(r.zone());
                QVERIFY(r.fs.readAll(kPath).value().contains("\"zoneDiffMs\":0"));
            }   // the power goes: no flush
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(source.read().question == TimeQuestion::None);
        }
    }

    void aFileWhoseKeysDoNotAgreeIsAskedAbout() {
        const QByteArray head = "{\"schema\":1,\"lastSeenUtcMs\":" + QByteArray::number(qlonglong(kT0 - 1000));
        struct Case { QByteArray rest; bool asked; std::int64_t correction; };
        for (const Case& c : {Case{",\"correctionMs\":600000,\"utcOffsetMs\":600000,\"zoneDiffMs\":0}", false, 600000},
                              Case{",\"correctionMs\":600000,\"utcOffsetMs\":600000}", true, 600000},                                    // one key missing
                              Case{",\"correctionMs\":600000,\"zoneDiffMs\":0}", true, 600000},
                              Case{",\"correctionMs\":0,\"utcOffsetMs\":0}", true, 0},
                              Case{",\"correctionMs\":0,\"zoneDiffMs\":0}", true, 0},
                              Case{",\"correctionMs\":600001,\"utcOffsetMs\":600000,\"zoneDiffMs\":0}", true, 600001},                   // the three disagree
                              Case{",\"correctionMs\":600000,\"utcOffsetMs\":null,\"zoneDiffMs\":0}", true, 600000},
                              Case{",\"correctionMs\":600000,\"utcOffsetMs\":600000,\"zoneDiffMs\":null}", true, 600000},
                              Case{",\"correctionMs\":600000,\"utcOffsetMs\":\"600000\",\"zoneDiffMs\":0}", true, 600000},
                              Case{",\"correctionMs\":0,\"utcOffsetMs\":null,\"zoneDiffMs\":7200000}", false, 0},
                              Case{",\"correctionMs\":0,\"utcOffsetMs\":null,\"zoneDiffMs\":null}", false, 0}}) {
            Rig r;
            r.fs.putDurable(kPath, head + c.rest);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY2(store.correctionUnconfirmed() == c.asked, c.rest.constData());
            QCOMPARE(store.correctionMs(), c.correction);   // shown as an older app would
        }
    }

    // A file of 1.0.0-1.0.2. With a correction it is shown by that app's sum, asked about until somebody answers, and tied by the answer. Without one
    // there is nothing to ask. The same file appears when 1.0.2 has written over the new one after a rollback.
    void aFileOfAnOlderAppIsAskedAboutOnceAndThenTied() {
        for (const bool byPhone : {false, true}) {
            Rig r;
            r.fs.putDurable(kPath, oldJson(600000));
            for (int start = 0; start < 2; ++start) {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                QCOMPARE(source.read().warnings, kDoubt);
                QCOMPARE(source.read().utc.ms, kT0 + 600000);
                QVERIFY(store.flush().ok());
                QVERIFY(!r.fs.readAll(kPath).value().contains("utcOffsetMs"));   // not tied by itself
            }
            {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                QVERIFY((byPhone ? source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0 + 600000}).id) : source.acknowledgeClock()).ok());
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
            }
            QVERIFY(r.fs.readAll(kPath).value().contains("\"utcOffsetMs\":600000"));
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
            QCOMPARE(source.read().utc.ms, kT0 + 600000);
        }
        for (const int offset : {10800, 18000}) {
            Rig r;
            r.clock.setOsOffsetSeconds(offset);
            r.fs.putDurable(kPath, oldJson(0));
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(source.read().question == TimeQuestion::None);   // the difference of the zones is learned silently
            QVERIFY(r.fs.readAll(kPath).value().contains("\"zoneDiffMs\":" + QByteArray::number((offset - 10800) * 1000)));
        }
    }

    // Windows' zone changes under a phone's time: nothing is asked now, and the mark for the next start is on the disk before the reading returns.
    void aZoneChangeUnderATiedTimeIsMarkedAtOnce() {
        for (const bool refuses : {false, true}) {
            Rig r;
            r.clock.setOsOffsetSeconds(18000);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0}).id).ok());
            r.fs.resetCounters();
            source.read();
            QCOMPARE(r.fs.steps(), 0);
            if (refuses) r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
            r.clock.setOsOffsetSeconds(10800);
            const TimeReading now = source.read();
            QCOMPARE(now.utc.ms, kT0);
            QVERIFY(now.question == TimeQuestion::None);
            QCOMPARE(r.fs.readAll(kPath).value().contains("\"unconfirmed\":true"), !refuses);
            QCOMPARE(r.fs.readAll(kPath).value().contains("\"zoneDiffMs\":0"), !refuses);
            r.fs.resetCounters();
            for (int i = 0; i < 100; ++i) QVERIFY(source.read().question == TimeQuestion::None);
            QCOMPARE(r.fs.steps(), 0);   // one write for one change
            if (refuses) {
                QVERIFY(store.dirty());
                QVERIFY(store.flush().ok());   // the hourly one tries again
            }
            for (int start = 0; start < 2; ++start) {   // and the question waits for an answer, whatever happens to the power
                FileTimeStore next(r.df, kPath);
                QVERIFY(next.load().ok());
                TimeSource after(r.clock, r.zone(), kBuild, next);
                QVERIFY(after.read().question == TimeQuestion::Confirm);
                QCOMPARE(after.read().utc.ms, kT0);
                if (start == 1) QVERIFY(after.acknowledgeClock().ok());
            }
            FileTimeStore last(r.df, kPath);
            QVERIFY(last.load().ok());
            QVERIFY(!last.correctionUnconfirmed());
        }
    }

    // Ruling 657: «نعم» after the change, in the same run, leaves the mark in the file, in the write that confirms; the answer at a later start of the app takes it
    // away. Over a newer app's file there is no mark to keep, and «نعم» to Windows' own time does not hold an update.
    void theMarkStaysInTheFileUntilALaterStartIsAnswered() {
        Rig r;
        r.clock.setOsOffsetSeconds(18000);
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0}).id).ok());
            r.clock.setOsOffsetSeconds(10800);
            source.read();
            QVERIFY(source.acknowledgeClock().ok());
            QVERIFY(!store.dirty());
            QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
            QVERIFY(!source.read().lostAtRestart);
            QVERIFY(r.fs.readAll(kPath).value().contains("\"unconfirmed\":true"));
            QVERIFY(store.setLastSeen(common::UtcMs{kT0 + 3600000}).ok());
            QVERIFY(store.flush().ok());   // the hourly write keeps it
            QVERIFY(r.fs.readAll(kPath).value().contains("\"unconfirmed\":true"));
        }
        for (int start = 0; start < 4; ++start) {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QCOMPARE(source.read().question == TimeQuestion::Confirm, start < 2);
            if (start == 1) {
                QVERIFY(source.acknowledgeClock().ok());
                QVERIFY(!r.fs.readAll(kPath).value().contains("unconfirmed"));
            }
        }
        Rig n;
        n.fs.putDurable(kPath, kNewer);
        n.clock.setOsOffsetSeconds(18000);
        FileTimeStore store(n.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(n.clock, n.zone(), kBuild, store);
        QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0}).id).ok());
        QVERIFY(source.read().lostAtRestart);
        n.clock.setOsOffsetSeconds(10800);
        source.read();
        QVERIFY(store.saved().askNextStart);
        QVERIFY(source.acknowledgeClock().ok());
        QVERIFY(!source.read().lostAtRestart);   // marked, and the next start shows the same time
    }

    // The same for a plain wall, where the question is up at once: it is on the disk, and the power may go.
    void theQuestionOfAChangedZoneIsOnTheDiskAtOnce() {
        Rig r;
        r.clock.setOsOffsetSeconds(0);
        r.fs.putDurable(kPath, oldJson(0));
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            source.read();
            QVERIFY(store.flush().ok());
            r.clock.setOsOffsetSeconds(10800);
            QVERIFY(source.read().question == TimeQuestion::ZoneChanged);
            QVERIFY(!store.dirty());
            r.fs.resetCounters();
            for (int i = 0; i < 100; ++i) source.read();
            QCOMPARE(r.fs.steps(), 0);
        }
        for (int start = 0; start < 3; ++start) {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            const TimeReading shown = source.read();
            QVERIFY(shown.question == TimeQuestion::ZoneChanged);
            QVERIFY(!shown.wallBeforeChange);   // ruling 676
            if (start == 2) {
                r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
                QVERIFY(!source.acknowledgeClock().ok());   // not saved: still up
                QVERIFY(source.read().question == TimeQuestion::ZoneChanged);
                QVERIFY(source.acknowledgeClock().ok());
            }
        }
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QVERIFY(source.read().question == TimeQuestion::None);
    }

    // «نعم» moves the stamp forward as well as back, and both are on the disk before the call returns.
    void theOperatorsYesIsOnTheDiskBeforeItReturns() {
        for (const std::int64_t by : {std::int64_t(3600000), std::int64_t(-3600000)}) {
            Rig r;
            r.fs.putDurable(kPath, timeJson(0, kT0));
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            r.clock.setUtc(common::UtcMs{kT0 + by});
            QVERIFY(source.acknowledgeClock().ok());
            QVERIFY(!store.dirty());
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.lastSeen()->ms, kT0 + by);
            // the disk refuses: the caller hears of it and the stamp stays
            r.clock.advanceMs(60000);
            r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
            QVERIFY(!source.acknowledgeClock().ok());
            QCOMPARE(store.lastSeen()->ms, kT0 + by);
        }
    }

    // Ruling 603 with the tie: a phone's time with k = 0 is lost at a restart when the zones disagree, because Windows' wall fields are hours off.
    void aTiedZeroOverANewerAppsFileIsLostAtARestartWhenTheZonesDisagree() {
        for (const int offset : {0, 10800}) {
            Rig r;
            r.clock.setOsOffsetSeconds(offset);
            r.fs.putDurable(kPath, kNewer);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0}).id).ok());
            QCOMPARE(source.read().utc.ms, kT0);
            QCOMPARE(source.read().lostAtRestart, offset == 0);
            QCOMPARE(r.fs.readAll(kPath).value(), kNewer);
        }
    }

    // ---- M-G5 Phase 1: what a confirmed correction is worth after a restart ---------------------------------------------------------

    // Dead battery, the phone's time confirmed 30 minutes after the start, power cut 20 minutes later, before the hourly flush. The PC starts at the
    // BIOS date again: the old correction gave a time 49 minutes behind, and nothing on the disk could tell.
    void deadCmosPowerCutBeforeFlushIsNotSilent() {
        constexpr common::UtcMs kBios{1230768000000LL};   // 2009-01-01
        constexpr std::int64_t kMin = 60000;
        Rig r;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            r.clock.setUtc(common::plusMs(kBios, 30 * kMin));
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(source.read().warnings & kTimeWarningBeforeBuild);
            const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0});
            QVERIFY(source.confirmProposal(p.id).ok());
            r.clock.advanceMs(20 * kMin);
            QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
            QCOMPARE(source.read().utc.ms, kT0 + 20 * kMin);
            QVERIFY(source.read().lostAtRestart);   // ruling 568: the file store says so too
        }
        r.clock.setUtc(common::plusMs(kBios, kMin));
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        const TimeReading shown = source.read();
        QVERIFY2(shown.warnings & kTimeWarningBeforeBuild, qPrintable(QString::number(qlonglong(shown.utc.ms - kT0))));
        QCOMPARE(shown.correctionMs, std::int64_t(0));
        QVERIFY(!shown.lostAtRestart);
        QVERIFY(shown.warnings & kTimeWarningCorrectionUnconfirmed);   // the question waits behind the date before the build
        QVERIFY(trustOf(shown.warnings) == TimeTrust::Unset);
        // the next flush saves the drop, and a start after that finds the same
        QVERIFY(store.flush().ok());
        QVERIFY(!r.fs.readAll(kPath).value().contains("perRun"));
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.correctionMs(), std::int64_t(0));
        QVERIFY(next.correctionUnconfirmed());
    }

    // The battery is sound and Windows is only behind, by so much that it was before the build when the phone's time was confirmed. The PC is off
    // long enough for Windows to pass the build and the stamp: the dropped correction is missing, and nothing but the question can tell.
    void aDroppedPerRunCorrectionIsAskedAboutOnceWindowsHasPassedTheBuild() {
        constexpr std::int64_t kHour = 3600000;
        struct Case { std::int64_t behind, off; };
        for (const Case c : {Case{48 * kHour, 72 * kHour}, Case{5 * kHour, 9 * kHour}}) {
            for (const int answer : {0, 1, 2}) {   // the phone; Windows set right, then «نعم»; Windows set right, then its time taken
                Rig r;
                common::UtcMs right{kBuild.ms + c.behind - kHour};
                r.clock.setUtc(common::plusMs(right, -c.behind));
                {
                    FileTimeStore store(r.df, kPath);
                    QVERIFY(store.load().ok());
                    TimeSource source(r.clock, r.zone(), kBuild, store);
                    QVERIFY(source.confirmProposal(source.proposeFromPhone(right).id).ok());
                    QCOMPARE(source.read().utc.ms, right.ms);
                    QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
                    QVERIFY(source.read().lostAtRestart);
                    QVERIFY(store.flush().ok());
                }
                r.clock.advanceMs(c.off);
                right = common::plusMs(right, c.off);
                for (int start = 0; start < 2; ++start) {   // and again at the start after that, until somebody answers
                    FileTimeStore store(r.df, kPath);
                    QVERIFY(store.load().ok());
                    TimeSource source(r.clock, r.zone(), kBuild, store);
                    const TimeReading shown = source.read();
                    QCOMPARE(common::diffMs(shown.utc, right), -c.behind);
                    QVERIFY(trustOf(shown.warnings) == TimeTrust::Doubt);
                    QVERIFY(!shown.lostAtRestart);
                    QVERIFY(store.flush().ok());
                }
                {
                    FileTimeStore store(r.df, kPath);
                    QVERIFY(store.load().ok());
                    TimeSource source(r.clock, r.zone(), kBuild, store);
                    if (answer == 0) {
                        QVERIFY(source.confirmProposal(source.proposeFromPhone(right).id).ok());
                    } else {
                        r.clock.setUtc(right);
                        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);   // a repaired Windows is still asked about, once
                        QVERIFY((answer == 1 ? source.acknowledgeClock() : source.useWindowsTime()).ok());
                    }
                    const TimeReading answered = source.read();
                    QCOMPARE(answered.utc.ms, right.ms);
                    QVERIFY(trustOf(answered.warnings) == TimeTrust::Trusted);
                    QVERIFY(!answered.lostAtRestart);   // Windows is after the build now: saved for good
                }
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                QCOMPARE(source.read().utc.ms, right.ms);
                // (a correction of a day or more is asked about at every start: ruling 378)
                QVERIFY(trustOf(source.read().warnings) == (answer == 0 && c.behind >= kDoubtCorrectionMs ? TimeTrust::Doubt : TimeTrust::Trusted));
            }
        }
    }

    // Rulings 590, 613, 614: the wall says «fix Windows» over a dead battery; a phone's time is confirmed, and then somebody does fix it. The wall showed 17
    // years too many, Trusted, until the next start.
    void windowsRepairedUnderAPerRunCorrectionIsAskedAboutAtWindowsTime() {
        for (const QString& disk : {QStringLiteral("ok"), QStringLiteral("newer file"), QStringLiteral("refuses")}) {
            const bool newerFile = disk == QLatin1String("newer file");
            const bool refuses = disk == QLatin1String("refuses");
            for (const int answer : {0, 1, 2}) {   // the phone, «نعم», Windows' time
                Rig r;
                if (newerFile) r.fs.putDurable(kPath, kNewer);
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                r.clock.setUtc(common::UtcMs{1262304000000LL});   // 2010-01-01
                QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0}).id).ok());
                r.fs.resetCounters();
                for (int i = 0; i < 100; ++i) QVERIFY(source.read().lostAtRestart);
                QCOMPARE(r.fs.steps(), 0);   // looking for a set clock costs the disk nothing
                const common::UtcMs right{kT0 + 60000};
                r.clock.setUtc(right);
                if (refuses) r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 2);   // its end, and the first difference
                const TimeReading shown = source.read();   // the first reading after the repair: the sum is never shown
                QCOMPARE(common::diffMs(shown.utc, right), std::int64_t(0));
                QCOMPARE(shown.correctionMs, std::int64_t(0));
                QVERIFY(trustOf(shown.warnings) == TimeTrust::Doubt);
                QVERIFY(!shown.lostAtRestart);
                QCOMPARE(store.lastSeen()->ms, kT0);   // and it never reached the stamp
                if (refuses) QVERIFY(store.dirty());
                if (newerFile) QCOMPARE(r.fs.readAll(kPath).value(), kNewer);
                r.fs.resetCounters();
                for (int i = 0; i < 100; ++i) source.read();
                QCOMPARE(r.fs.steps(), 0);   // written on the event, and not again
                if (!newerFile) {
                    for (const bool flushed : {false, true}) {   // a power cut before the hourly flush, and after it
                        if (flushed) QVERIFY(store.flush().ok());
                        QCOMPARE(r.fs.readAll(kPath).value().contains("perRun"), refuses && !flushed);
                        if (!refuses || flushed) QVERIFY(r.fs.readAll(kPath).value().contains("\"correctionMs\":0"));   // what 1.0.2 would add
                        FileTimeStore next(r.df, kPath);
                        QVERIFY(next.load().ok());
                        QCOMPARE(next.correctionMs(), std::int64_t(0));
                        QVERIFY(next.correctionUnconfirmed());
                    }
                }
                if (answer == 0) {
                    const TimeProposal p = source.proposeFromPhone(right);
                    QVERIFY(p.ackOnly);
                    QVERIFY(source.confirmProposal(p.id).ok());
                } else {
                    QVERIFY((answer == 1 ? source.acknowledgeClock() : source.useWindowsTime()).ok());
                }
                QCOMPARE(source.read().utc.ms, right.ms);
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
                FileTimeStore next(r.df, kPath);
                QVERIFY(next.load().ok());
                QCOMPARE(next.correctionUnconfirmed(), newerFile);
            }
        }
    }

    // Ruling 378: a correction of a day or more comes back, with the question, whether the clock was behind (but after the build) or ahead. Without
    // the question a PC whose clock jumped meanwhile would show a wrong date as right.
    void largeCorrectionReloadIsDoubtNeverSilent() {
        constexpr std::int64_t kDay = 24LL * 3600 * 1000;
        for (const std::int64_t off : {-2 * kDay, 2 * kDay, -kDay, kDay}) {   // Windows' clock against the right time
            Rig r;
            const common::UtcMs right{kBuild.ms + 10 * kDay};
            r.clock.setUtc(common::plusMs(right, off));
            {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                const TimeProposal p = source.proposeFromPhone(right);
                QVERIFY(source.confirmProposal(p.id).ok());
                QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));   // in the run that confirmed it: no question
                QVERIFY(store.flush().ok());
            }
            r.clock.advanceMs(60000);
            {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                QCOMPARE(source.read().warnings, kDoubt);
                QCOMPARE(source.read().correctionMs, -off);             // kept: the times show
                QCOMPARE(source.read().utc.ms, right.ms + 60000);
                QVERIFY(source.acknowledgeClock().ok());                 // one «نعم»
                QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
                QCOMPARE(source.read().correctionMs, -off);
            }
            FileTimeStore again(r.df, kPath);   // and it asks at every start
            QVERIFY(again.load().ok());
            QVERIFY(again.correctionUnconfirmed());
        }
    }

    // The same for a file that 1.0.2 wrote (it knows nothing of either rule).
    void aLargeCorrectionOfAnOlderVersionIsDoubtToo() {
        Rig r;
        r.fs.putDurable(kPath, oldJson(6000LL * 24 * 3600 * 1000));
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QVERIFY(store.correctionUnconfirmed());
        QCOMPARE(store.correctionMs(), std::int64_t(6000LL * 24 * 3600 * 1000));
    }

    // ... and when Windows is still before the build, the «نعم» to it holds for that run only, like a phone's time confirmed there.
    void anAcknowledgedCorrectionOverADeadBatteryHoldsForThatRunOnly() {
        Rig r;
        const common::UtcMs bios{1230768000000LL};
        r.clock.setUtc(bios);
        r.fs.putDurable(kPath, oldJson(kT0 - bios.ms));
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QCOMPARE(source.read().warnings, kDoubt);
            QVERIFY(source.acknowledgeClock().ok());
            QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
            QCOMPARE(source.read().utc.ms, kT0);
        }
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QVERIFY(source.read().warnings & kTimeWarningBeforeBuild);
        QCOMPARE(source.read().correctionMs, std::int64_t(0));
    }

    // A newer app's file cannot be written: the phone's time confirmed at the wall holds for this run, as «نعم» always did, and the next start asks.
    void aPhoneTimeConfirmedOverANewerAppsFileHoldsForThisRun() {
        Rig r;
        r.fs.putDurable(kPath, kNewer);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 600000});
        QVERIFY(source.confirmProposal(p.id).ok());
        QCOMPARE(source.read().correctionMs, std::int64_t(600000));
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
        QCOMPARE(r.fs.readAll(kPath).value(), kNewer);
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QVERIFY(next.correctionUnconfirmed());
    }

    // Rulings 584, 603: a confirmation over a newer app's file lives only in this run. The time is lost at a restart when the next start shows another
    // one: after a phone's time, not after «نعم» or Windows' time with no correction, where only the question comes back. Windows' time is after
    // the build here, so nothing of it comes from perRun.
    void overANewerAppsFileOnlyAPhonesTimeIsLostAtARestart() {
        for (const bool lastGood : {false, true}) {   // the newer app's file is the main one, or only its last-good copy is left
            for (const int by : {0, 1, 2, 3}) {       // the phone, the phone agreeing with the time shown, «نعم», Windows' time
                Rig r;
                r.fs.putDurable(lastGood ? kLastGood : kPath, kNewer);
                if (lastGood) r.fs.putDurable(kPath, "garbage");
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
                QVERIFY(!source.read().lostAtRestart);   // nothing confirmed, nothing to lose
                if (by < 2) {
                    const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + (by == 0 ? 600000 : 0)});
                    QCOMPARE(p.ackOnly, by == 1);
                    QVERIFY(!source.read().lostAtRestart);   // asked, not answered
                    QVERIFY(source.confirmProposal(p.id).ok());
                } else {
                    QVERIFY((by == 2 ? source.acknowledgeClock() : source.useWindowsTime()).ok());
                }
                const TimeReading confirmed = source.read();
                QVERIFY(trustOf(confirmed.warnings) == TimeTrust::Trusted);
                QCOMPARE(confirmed.lostAtRestart, by == 0);
                QVERIFY(store.flush().ok());   // a flush saves nothing here
                QCOMPARE(source.read().lostAtRestart, by == 0);
                FileTimeStore next(r.df, kPath);
                QVERIFY(next.load().ok());
                TimeSource after(r.clock, r.zone(), kBuild, next);
                QVERIFY(trustOf(after.read().warnings) == TimeTrust::Doubt);   // the confirmation is gone
                QVERIFY(!after.read().lostAtRestart);
                QCOMPARE(after.read().utc.ms != confirmed.utc.ms, confirmed.lostAtRestart);   // what the answer promised
                // somebody puts this app's own files back: the next confirmation is saved, and nothing is left to lose
                r.fs.putDurable(kPath, timeJson(0));
                r.fs.putDurable(kLastGood, timeJson(0));
                QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0 + 1200000}).id).ok());
                QCOMPARE(source.read().correctionMs, std::int64_t(1200000));
                QVERIFY(!source.read().lostAtRestart);
            }
        }
    }

    // Ruling 584: a write that merely failed (disk full, file locked) confirms nothing. The caller gets the error, the time shown stays as it was,
    // and so does the answer; no time is ever held in memory only for this reason.
    void aConfirmationThatCouldNotBeSavedLeavesNothingToLose() {
        for (const char* code : {storage::kErrNoSpace, storage::kErrTransient}) {
            for (const bool dead : {false, true}) {   // dead: a time that lives only in this run is in force already, and stays so
                Rig r;
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                if (dead) {
                    r.clock.setUtc(common::UtcMs{1230768000000LL});
                    QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0}).id).ok());
                }
                const std::int64_t before = source.read().correctionMs;
                QCOMPARE(source.read().lostAtRestart, dead);
                const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 600000});
                r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), code, 100000);
                QCOMPARE(QString::fromStdString(source.confirmProposal(p.id).error().code), QString::fromLatin1(code));
                QCOMPARE(source.read().correctionMs, before);
                QCOMPARE(source.read().lostAtRestart, dead);
                r.fs.clearFailures();
                QVERIFY(source.confirmProposal(p.id).ok());   // the question is still open: the second try saves it
                QCOMPARE(source.read().correctionMs, before + 600000);
                QCOMPARE(source.read().lostAtRestart, dead);
            }
        }
    }

    // «نعم», or the phone agreeing with the time shown, over a disk that refuses: the caller gets the error, so the question has to stay. Windows
    // is 3 h behind here; the stamp moved back in memory alone would call that time Trusted until the next start.
    void aStampThatCouldNotBeSetBackLeavesTheQuestion() {
        for (const char* code : {storage::kErrNoSpace, storage::kErrTransient}) {
            for (const bool byPhone : {true, false}) {
                Rig r;
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
                QVERIFY(store.flush().ok());
                const std::int64_t stamp = store.lastSeen()->ms;
                r.clock.setUtc(common::UtcMs{kT0 - 3 * 3600000});
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
                const TimeProposal p = source.proposeFromPhone(r.clock.nowUtc());
                QVERIFY(p.ackOnly);
                const auto confirm = [&] { return byPhone ? source.confirmProposal(p.id) : source.acknowledgeClock(); };
                r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), code, 100000);
                QCOMPARE(QString::fromStdString(confirm().error().code), QString::fromLatin1(code));
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
                QCOMPARE(store.lastSeen()->ms, stamp);
                r.fs.clearFailures();
                QVERIFY(confirm().ok());   // the second try
                QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
                FileTimeStore next(r.df, kPath);
                QVERIFY(next.load().ok());
                QCOMPARE(next.lastSeen()->ms, kT0 - 3 * 3600000);
            }
        }
    }

    // Over a newer app's file that same confirmation holds for this run, as every other one does: the question would otherwise never end.
    void aStampSetBackOverANewerAppsFileHoldsForThisRun() {
        Rig r;
        r.fs.putDurable(kPath, kNewer);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QVERIFY(source.acknowledgeClock().ok());
        r.clock.setUtc(common::UtcMs{kT0 - 3 * 3600000});
        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
        QVERIFY(source.acknowledgeClock().ok());
        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
        QVERIFY(!source.read().lostAtRestart);   // Windows' own time: the next start shows it too, with the question
        QCOMPARE(r.fs.readAll(kPath).value(), kNewer);
    }

    void aSmallCorrectionConfirmedAfterTheBuildSurvivesReload() {
        Rig r;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 24LL * 3600 * 1000 - 1});
            QVERIFY(source.confirmProposal(p.id).ok());
        }
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().correctionMs, std::int64_t(24LL * 3600 * 1000 - 1));
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
    }

    // One write: whatever step the power cut hits, the file holds the old pair or the new pair, never the new correction with the old stamp.
    void confirmationWritesStampAndCorrectionTogether() {
        const auto confirm = [](MemoryFileOps& fs) {
            storage::DurableFiles df(fs, storage::RetryPolicy::noWait());
            FileTimeStore store(df, kPath);
            if (!store.load().ok()) return false;
            common::FakeClock clock(common::UtcMs{kT0}, 10800);
            TimeSource source(clock, loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad")).value(), kBuild, store);
            return source.confirmProposal(source.proposeFromPhone(common::UtcMs{kT0 + 600000}).id).ok();   // no flush()
        };
        MemoryFileOps ref;
        ref.putDurable(kPath, timeJson(0));
        ref.resetCounters();
        QVERIFY(confirm(ref));
        const int total = ref.steps();
        int states = 0;
        for (int k = 0; k <= total; ++k) {
            MemoryFileOps fs;
            fs.putDurable(kPath, timeJson(0));
            fs.resetCounters();
            if (k < total) fs.failAfterSteps(k);
            (void)confirm(fs);
            for (const auto& d : fs.powerCutStates()) {
                ++states;
                storage::DurableFiles df(*d, storage::RetryPolicy::noWait());
                FileTimeStore store(df, kPath);
                QVERIFY(store.load().ok());
                QVERIFY(store.lastSeen().has_value());
                if (store.correctionMs() == 0) QCOMPARE(store.lastSeen()->ms, kT0 - 1000);
                else QCOMPARE(store.lastSeen()->ms, kT0 + 600000);
                if (k == total) QCOMPARE(store.correctionMs(), std::int64_t(600000));
            }
        }
        QVERIFY(states > total);
    }

    // The mark of a correction that held for one run, in every place it can be read from.
    void aPerRunCorrectionIsDroppedWhereverItIsReadFrom() {
        const QByteArray perRun = "{\"schema\":1,\"lastSeenUtcMs\":" + QByteArray::number(qlonglong(kT0 - 1000)) + ",\"correctionMs\":600000,\"perRun\":true}";
        {   // main lost, last-good holds it: 0, with the question (something was lost)
            Rig r;
            r.fs.putDurable(kPath, "garbage");
            r.fs.putDurable(kLastGood, perRun);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QCOMPARE(store.correctionMs(), std::int64_t(0));
            QVERIFY(store.correctionUnconfirmed());
        }
        {   // main locked at first, read later: 0 in use all the time, with the question
            Rig r;
            r.fs.putDurable(kPath, perRun);
            r.fs.putDurable(kLastGood, perRun);
            r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
            FileTimeStore store(r.df, kPath);
            QVERIFY(!store.load().ok());
            QCOMPARE(store.correctionMs(), std::int64_t(0));
            r.fs.clearFailures();
            QVERIFY(store.load().ok());
            QCOMPARE(store.correctionMs(), std::int64_t(0));
            QVERIFY(store.correctionUnconfirmed());
        }
        {   // a mark that is neither true nor false asks the operator
            Rig r;
            r.fs.putDurable(kPath, "{\"schema\":1,\"lastSeenUtcMs\":5,\"correctionMs\":600000,\"perRun\":7}");
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.correctionUnconfirmed());
        }
        {   // the hourly flush of the run keeps the mark
            Rig r;
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.confirmTime(tied(600000, true), common::UtcMs{kT0}).ok());
            QVERIFY(store.setLastSeen(common::UtcMs{kT0 + 3600000}).ok());
            QVERIFY(store.flush().ok());
            QVERIFY(r.fs.readAll(kPath).value().contains("\"perRun\":true"));
            QCOMPARE(store.correctionMs(), std::int64_t(600000));   // in this run it holds
            r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
            QVERIFY(!store.confirmTime(tied(0), common::UtcMs{kT0}).ok());   // refused: the mark stays with its correction
            QVERIFY(store.onlyThisRun());
            QVERIFY(store.setLastSeen(common::UtcMs{kT0 + 7200000}).ok());
            QVERIFY(store.flush().ok());
            QVERIFY(r.fs.readAll(kPath).value().contains("\"perRun\":true"));
        }
    }

    void aRefusedWriteLeavesTheCorrectionAlone() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        r.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1);
        QVERIFY(!confirm(store, 600000).ok());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
    }

    // Ruling 77: last-good can be neither read nor replaced, or only not replaced. Corrections and stamps are saved, also after restarts.
    void aStuckLastGoodStopsNoSave() {
        for (const bool unreadable : {true, false}) {
            Rig r;
            r.fs.putDurable(kPath, timeJson(0, 1796900000000));
            r.fs.putDurable(kLastGood, timeJson(5000, 1796800000000));
            if (unreadable) r.fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
            r.fs.injectFailure(Op::Replace, kLastGood, storage::kErrTransient, 100000);
            for (int start = 1; start <= 3; ++start) {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                QCOMPARE(store.correctionMs(), std::int64_t(60000) * (start - 1));
                r.fs.resetCounters();
                QVERIFY(confirm(store, 60000 * start).ok());
                int waited = 0;
                for (const int ms : r.fs.pauses()) waited += ms;
                QVERIFY2(waited <= FileTimeStore::kMaxPauseMs, qPrintable(QString::number(waited)));
                QVERIFY(store.setLastSeen(common::UtcMs{kT0 + start}).ok());
                QVERIFY(store.flush().ok());
                QVERIFY(!store.dirty());
            }
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.lastSeen()->ms, kT0 + 3);
        }
    }

    // The main file is damaged or gone as well, and last-good, unreadable, may hold a correction: the hourly stamp never writes over it, a
    // correction confirmed at the wall does.
    void anUnreadableLastGoodBesideADamagedMain() {
        for (const bool missing : {true, false}) {
            Rig r;
            if (!missing) r.fs.putDurable(kPath, "garbage");
            r.fs.putDurable(kLastGood, timeJson(600000, 1796900000000));
            r.fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            FileTimeStore store(r.df, kPath);
            QVERIFY(!store.load().ok());
            QVERIFY(store.setLastSeen(common::UtcMs{kT0}).ok());
            QVERIFY(!store.flush().ok());
            QVERIFY(store.loadPending());
            {
                r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
                QVERIFY(!confirm(store, 7000).ok());   // refused: everything as before
                QCOMPARE(store.correctionMs(), std::int64_t(0));
                QVERIFY(store.loadPending());
            }
            QVERIFY(confirm(store, 7000).ok());
            QVERIFY(!store.loadPending());
            r.fs.clearFailures();
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.correctionMs(), std::int64_t(7000));
            QCOMPARE(next.lastSeen()->ms, kT0);
        }
    }

    // Ruling 97, every state of the two files and the mark: the correction in use is the confirmed one, or the operator is asked.
    void noStateShiftsTheTimeSilently_data() {
        QTest::addColumn<QString>("main");
        QTest::addColumn<QString>("lastGood");
        QTest::addColumn<QString>("mark");
        for (const char* m : {"ok", "missing", "damaged", "unreadable", "newer"})
            for (const char* l : {"ok", "missing", "damaged", "unreadable", "newer"})
                for (const char* k : {"none", "stale", "pending", "unreadable"})
                    QTest::newRow(qPrintable(QStringLiteral("main %1, last-good %2, mark %3").arg(QLatin1String(m), QLatin1String(l), QLatin1String(k))))
                        << QString::fromLatin1(m) << QString::fromLatin1(l) << QString::fromLatin1(k);
    }
    void noStateShiftsTheTimeSilently() {
        QFETCH(QString, main);
        QFETCH(QString, lastGood);
        QFETCH(QString, mark);
        const QString markPath = storage::DurableFiles::staleMarkPath(kPath);
        constexpr std::int64_t kConfirmed = 7200000, kOlder = 3600000;
        Rig r;
        const auto put = [&](const QString& path, const QString& state, std::int64_t correction) {
            if (state == "missing") return;
            r.fs.putDurable(path, state == "damaged" ? QByteArray("garbage") : state == "newer" ? kNewer : timeJson(correction, kT0 + correction));   // seen a moment ago: no start of Windows since
            if (state == "unreadable") r.fs.injectFailure(Op::ReadAll, path, storage::kErrIo, 100000);
        };
        put(kPath, main, kConfirmed);
        put(kLastGood, lastGood, kOlder);
        if (mark != "none") r.fs.putDurable(markPath, mark == "pending" ? "pending\n" : "stale\n");
        if (mark == "unreadable") r.fs.injectFailure(Op::ReadAll, markPath, storage::kErrIo, 100000);
        const QByteArray mainBytes = main == "unreadable" ? timeJson(kConfirmed, kT0 + kConfirmed) : r.fs.readAll(kPath).valueOr(QByteArray());

        FileTimeStore store(r.df, kPath);
        const bool loaded = store.load().ok();
        TimeSource source(r.clock, r.zone(), kBuild, store);
        const TimeReading shown = source.read();
        const bool silent = (shown.warnings & kTimeWarningCorrectionUnconfirmed) == 0;
        const bool firstRun = main == "missing" && lastGood == "missing" && mark == "none";
        QCOMPARE(silent, main == "ok" || firstRun);
        if (!silent) QVERIFY(shown.warnings & kTimeWarningBeforeLastSeen);
        const bool trusted = lastGood == "ok" && (mark == "none" || mark == "pending") && main != "newer";
        QCOMPARE(shown.correctionMs, main == "ok" ? kConfirmed : trusted ? kOlder : std::int64_t(0));
        if (main == "unreadable") QVERIFY(!loaded);

        // The hour passes, the PC restarts: nobody has answered, so the question is still there.
        (void)store.flush();
        if (main == "unreadable") QCOMPARE(r.fs.readAll(kPath).ok(), false);
        if (!firstRun) {
            FileTimeStore next(r.df, kPath);
            (void)next.load();
            QCOMPARE(next.correctionUnconfirmed(), !silent);
            QCOMPARE(next.correctionMs(), shown.correctionMs);
        }

        // The answer. It cannot be saved over a main file that cannot be read: refused, and the question stays.
        const common::Status answered = source.acknowledgeClock();
        QCOMPARE(answered.ok(), main != "unreadable");
        QCOMPARE((source.read().warnings & kTimeWarningCorrectionUnconfirmed) == 0, main != "unreadable");
        QCOMPARE(source.read().correctionMs, shown.correctionMs);
        const bool newer = main == "newer" || (lastGood == "newer" && main != "ok" && main != "unreadable");
        if (main == "newer") QCOMPARE(r.fs.readAll(kPath).value(), kNewer);
        if (main == "unreadable") {
            r.fs.clearFailures();
            QCOMPARE(r.fs.readAll(kPath).value(), mainBytes);
            QVERIFY(store.load().ok());
            QCOMPARE(store.correctionMs(), kConfirmed);
            QCOMPARE(store.correctionUnconfirmed(), shown.correctionMs != kConfirmed);
            return;
        }
        FileTimeStore next(r.df, kPath);
        QCOMPARE(next.load().ok(), !(newer && main != "newer" && mark == "unreadable"));   // the newer last-good is still behind its mark
        QCOMPARE(next.correctionUnconfirmed(), newer);
        if (!newer) QCOMPARE(next.correctionMs(), shown.correctionMs);
    }

    // A main file that comes back with the correction that was in use all the time: no question.
    void aPassingLockAsksNothingWhenLastGoodAgrees() {
        Rig r;
        r.fs.putDurable(kPath, timeJson(600000));
        r.fs.putDurable(kLastGood, timeJson(600000, kT0 - 5000));
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        FileTimeStore store(r.df, kPath);
        QVERIFY(!store.load().ok());
        QCOMPARE(store.correctionMs(), std::int64_t(600000));
        QVERIFY(store.correctionUnconfirmed());
        r.fs.clearFailures();
        QVERIFY(store.load().ok());
        QVERIFY(!store.correctionUnconfirmed());
    }

    void aConfirmationThatCannotBeSavedChangesNothing() {
        Rig r;
        r.fs.putDurable(kPath, "garbage");
        r.fs.putDurable(kLastGood, timeJson(3600000));
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
        QVERIFY(!source.acknowledgeClock().ok());
        QCOMPARE(source.read().warnings, kDoubt);
        QCOMPARE(store.lastSeen()->ms, kT0 - 1000);
        // the phone's way ends it too
        const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 600000});
        QVERIFY(source.confirmProposal(p.id).ok());
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
        QCOMPARE(source.read().correctionMs, std::int64_t(600000));
    }

    // Ruling 75 for the time: a save that had to pass over a stuck last-good marks it. When main is lost afterwards, the correction from before
    // that save is not used; its stamp still is.
    void aStuckLastGoodIsMarkedAndItsCorrectionNotUsed() {
        Rig r;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.setLastSeen(common::UtcMs{kT0 - 1000}).ok());
            QVERIFY(confirm(store, 3600000).ok());
            QVERIFY(confirm(store, 3600001).ok());   // last-good now holds 3600000
            r.fs.injectFailure(Op::Replace, kLastGood, storage::kErrTransient, 1000);
            QVERIFY(confirm(store, 600000).ok());
            r.fs.clearFailures();
        }
        QVERIFY(r.fs.exists(storage::DurableFiles::staleMarkPath(kPath)));
        QVERIFY(r.fs.readAll(kLastGood).value().contains("\"correctionMs\":3600000,"));
        r.fs.putDurable(kPath, "garbage");
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        QCOMPARE(store.lastSeen()->ms, kT0 - 1000);
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, kDoubt);
    }

    // The open question is saved with the values by the next flush(), so it does not hang on the damaged files still being there.
    void theOpenQuestionIsSavedByTheNextFlush() {
        Rig r;
        r.fs.putDurable(kPath, "garbage");
        r.fs.putDurable(kLastGood, timeJson(3600000));
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.dirty());
            QVERIFY(store.flush().ok());
        }
        for (const QString& p : r.fs.paths())
            if (p != kPath) QVERIFY(r.fs.remove(p).ok());
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QCOMPARE(store.correctionMs(), std::int64_t(3600000));
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, kDoubt);
        QVERIFY(source.acknowledgeClock().ok());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QVERIFY(!next.correctionUnconfirmed());
        QCOMPARE(next.correctionMs(), std::int64_t(3600000));
    }

    // The same with the power cut after every step of a save, and main lost on top of it: whatever is on the disk, a correction that is used without
    // the question is the last confirmed one.
    void powerCutsNeverShiftTheTimeSilently_data() {
        QTest::addColumn<QByteArray>("main");
        QTest::addColumn<bool>("unreadable");   // last-good
        QTest::addColumn<bool>("stuck");
        QTest::addColumn<bool>("answer");       // confirm a new correction, or only save what is known
        for (const char* m : {"ok", "damaged", "missing"})
            for (const bool unreadable : {false, true})
                for (const bool stuck : {false, true})
                    for (const bool answer : {true, false})
                        QTest::newRow(qPrintable(QStringLiteral("main %1, last-good%2%3%4").arg(QLatin1String(m), unreadable ? QStringLiteral(" unreadable") : QString(),
                                                 stuck ? QStringLiteral(" stuck") : QString(), answer ? QStringLiteral(", confirmed") : QString())))
                            << (QByteArray(m) == "ok" ? timeJson(7200000) : QByteArray(m) == "damaged" ? QByteArray("garbage") : QByteArray()) << unreadable << stuck << answer;
    }
    void powerCutsNeverShiftTheTimeSilently() {
        QFETCH(QByteArray, main);
        QFETCH(bool, unreadable);
        QFETCH(bool, stuck);
        QFETCH(bool, answer);
        constexpr std::int64_t kOld = 7200000, kNew = 1800000;
        const bool mainOk = main == timeJson(kOld);
        const auto setup = [&](MemoryFileOps& fs) {
            if (!main.isEmpty()) fs.putDurable(kPath, main);
            fs.putDurable(kLastGood, timeJson(3600000, kT0 - 900000));
            if (unreadable) fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            if (stuck) fs.injectFailure(Op::Replace, kLastGood, storage::kErrIo, 100000);
        };
        const auto op = [&](MemoryFileOps& fs) {   // how far it got: 0 nothing confirmed, 1 confirmed
            storage::DurableFiles df(fs, storage::RetryPolicy::noWait());
            FileTimeStore store(df, kPath);
            (void)store.load();
            const bool confirmed = answer && confirm(store, kNew).ok();
            (void)store.setLastSeen(common::UtcMs{kT0});
            (void)store.flush();
            (void)store.setLastSeen(common::UtcMs{kT0 + 1});
            (void)store.flush();
            return confirmed;
        };
        MemoryFileOps ref;
        setup(ref);
        ref.resetCounters();
        QCOMPARE(op(ref), answer);
        const int total = ref.steps();
        int states = 0;
        for (int k = 0; k <= total; ++k) {
            for (const int partial : {0, 9, 1 << 20}) {
                MemoryFileOps fs;
                setup(fs);
                fs.resetCounters();
                if (k < total) fs.failAfterSteps(k);
                fs.setPartialWriteBytes(partial);
                const bool confirmed = op(fs);
                for (const char* then : {"nothing", "main damaged", "main gone"}) {
                    for (const auto& d : fs.powerCutStates()) {
                        ++states;
                        const bool lost = QByteArray(then) != "nothing";
                        if (lost) d->putDurable(kPath, "{torn");
                        if (QByteArray(then) == "main gone") QVERIFY(d->remove(kPath).ok());
                        storage::DurableFiles df(*d, storage::RetryPolicy::noWait());
                        FileTimeStore store(df, kPath);
                        QVERIFY(store.load().ok());
                        const QByteArray where = QByteArray("step ") + QByteArray::number(k) + ", then " + then + ": " + QByteArray::number(qlonglong(store.correctionMs()));
                        if (store.correctionUnconfirmed()) {
                            // asked although nothing was lost?
                            QVERIFY2(lost || (!mainOk && !confirmed), where.constData());
                            continue;
                        }
                        QVERIFY2(!lost, where.constData());
                        if (confirmed) QVERIFY2(store.correctionMs() == kNew, where.constData());
                        else QVERIFY2(store.correctionMs() == kNew ? answer : mainOk && store.correctionMs() == kOld, where.constData());
                    }
                }
            }
        }
        QVERIFY(states > 100);
    }

    void damagedFilesMeanNothingKnown_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("garbage") << QByteArray("\x00\x01garbage", 9);
        QTest::newRow("no schema") << QByteArray("{\"lastSeenUtcMs\":5,\"correctionMs\":0}");
        QTest::newRow("huge schema") << QByteArray("{\"schema\":1e300}");
        QTest::newRow("text stamp") << QByteArray("{\"schema\":1,\"lastSeenUtcMs\":\"5\",\"correctionMs\":0}");
        QTest::newRow("no correction") << QByteArray("{\"schema\":1,\"lastSeenUtcMs\":5}");
        QTest::newRow("fraction") << QByteArray("{\"schema\":1,\"lastSeenUtcMs\":5.5,\"correctionMs\":0}");
    }
    void damagedFilesMeanNothingKnown() {
        QFETCH(QByteArray, bytes);
        Rig r;
        r.fs.putDurable(kPath, bytes);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QVERIFY(!store.lastSeen());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, kDoubt);   // a correction may have been in it
        QVERIFY(source.acknowledgeClock().ok());    // and the next start has a good file again
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.lastSeen()->ms, kT0);
    }

    void aFileOfANewerAppIsNeverReplaced() {
        Rig r;
        const QByteArray newer = "{\"schema\":2,\"x\":1}";
        r.fs.putDurable(kPath, newer);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QVERIFY(store.setLastSeen(common::UtcMs{kT0}).ok());
        QVERIFY(store.flush().ok());
        QCOMPARE(r.fs.readAll(kPath).value(), newer);
    }

    void aLockedFileIsReadLaterAndNotOverwritten() {
        Rig r;
        r.fs.putDurable(kPath, timeJson(600000, 1796900000000));
        FileTimeStore store(r.df, kPath);
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        QVERIFY(!store.load().ok());
        int waited = 0;
        for (const int ms : r.fs.pauses()) waited += ms;
        QVERIFY2(waited <= FileTimeStore::kMaxPauseMs, qPrintable(QString::number(waited)));
        QVERIFY(store.loadPending());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        source.read();
        QVERIFY(store.setLastSeen(common::UtcMs{kT0}).ok());
        QVERIFY(!store.flush().ok());
        r.fs.clearFailures();
        QVERIFY(store.load().ok());
        QCOMPARE(source.read().correctionMs, std::int64_t(600000));
        // The wall showed the time without it meanwhile, and the operator may have set the Windows clock by that.
        QCOMPARE(source.read().warnings, kDoubt);
        QVERIFY(store.flush().ok());
        {
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QVERIFY(next.correctionUnconfirmed());
        }
        QVERIFY(source.acknowledgeClock().ok());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.correctionMs(), std::int64_t(600000));
        QVERIFY(next.lastSeen()->ms >= kT0);
    }

    void theBuildTimeIsSane() {
        QVERIFY(buildTimeFloor().ms >= 1767225600000LL);
        QVERIFY(buildTimeFloor().ms <= common::systemClock().nowUtc().ms + 24LL * 3600 * 1000);
    }

    // ---- A set clock on the disk (M-J plan 2.4, D8; ruling 732) ---------------------------------------------------------------------------

    void aJumpOnAPcWithNothingSavedIsWrittenWithItsQuestion() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        source.read();
        QVERIFY(!r.fs.exists(kPath));   // starting and reading leave a PC that has saved nothing untouched (ruling 732)
        r.clock.setUtc(common::UtcMs{kT0 + 3600000});
        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
        QVERIFY(r.fs.readAll(kPath).valueOr(QByteArray()).contains("\"unconfirmed\":true"));
    }

    /// 1.0.6 (E-2): a wrong date set by hand on a PC that was Unset since its install is still asked about after a power cut within the first hour.
    void aManualSetOnAPcWithNothingSavedSurvivesAPowerCut() {
        Rig r;
        r.clock.setUtc(common::UtcMs{kBuild.ms - 86400000LL * 365});
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(trustOf(source.read().warnings) == TimeTrust::Unset);
            source.expectManualSet();
            QVERIFY(!r.fs.exists(kPath));
            r.clock.setUtc(common::UtcMs{kT0 + 86400000LL * 30});
            QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
        }   // no flush()
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        TimeSource after(r.clock, r.zone(), kBuild, next);
        QVERIFY(trustOf(after.read().warnings) == TimeTrust::Doubt);
    }

    void aJumpIsOnTheDiskAtOnceWhereATimeJsonExists() {
        for (const bool phone : {true, false}) {
            Rig r;
            r.fs.putDurable(kPath, phone ? timeJson(600000, kT0 + 600000) : timeJson(0));   // the app alone started again
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            source.read();
            r.clock.setUtc(common::UtcMs{kT0 + 3 * 3600000});
            source.read();
            const QByteArray disk = r.fs.readAll(kPath).value();   // no flush
            if (phone) {
                QVERIFY2(disk.contains("\"utcOffsetMs\":-10200000"), disk.constData());
                QVERIFY2(disk.contains("\"correctionMs\":-10200000"), disk.constData());
                QVERIFY(!disk.contains("unconfirmed"));
            } else {
                QVERIFY2(disk.contains("\"unconfirmed\":true"), disk.constData());
            }
        }
    }

    // Row 26, tied and plain. A plain file is the case that hides: the set changes nothing that is kept (the wall follows Windows), and the question
    // in force meanwhile is only the one of the unreadable file, which the late reading of an intact file ends.
    void aJumpBeforeTheFileIsReadStaysAsked() {
     for (const std::int64_t correction : {std::int64_t(600000), std::int64_t(0)}) {
      for (const bool lastGood : {false, true}) {   // with last-good, the time in force meanwhile is the file's own
        Rig r;
        r.fs.putDurable(kPath, timeJson(correction));
        if (lastGood) r.fs.putDurable(kLastGood, timeJson(correction));
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        FileTimeStore store(r.df, kPath);
        QVERIFY(!store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
        r.clock.setUtc(common::UtcMs{kT0 + 3 * 3600000});
        QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
        r.fs.clearFailures();
        QVERIFY(store.load().ok());
        QVERIFY2(trustOf(source.read().warnings) == TimeTrust::Doubt,   // what was shown meanwhile is not the file's time: still asked
                 qPrintable(QStringLiteral("correction %1 last-good %2").arg(qlonglong(correction)).arg(lastGood)));
      }
     }
    }

    // ... and a read that failed once, with no set clock meanwhile, asks nothing more once the intact file is read (the signal is the set clock's,
    // not every keep() of a question that was already up).
    void aFileReadLateWithoutAJumpAsksNothingMore() {
        for (const bool lastGood : {false, true}) {
            Rig r;
            r.fs.putDurable(kPath, timeJson(0));
            if (lastGood) r.fs.putDurable(kLastGood, timeJson(0));
            r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
            FileTimeStore store(r.df, kPath);
            QVERIFY(!store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            QVERIFY(trustOf(source.read().warnings) == TimeTrust::Doubt);
            r.clock.advanceMs(60000);
            source.read();
            r.fs.clearFailures();
            QVERIFY(store.load().ok());
            QVERIFY(trustOf(source.read().warnings) == TimeTrust::Trusted);
        }
    }

    // Rollback (ruling 854): what 1.0.4 writes after a jump has only the keys 1.0.3 and 1.0.2 know, and each shows the time the wall showed or asks.
    // 1.0.3's reader is this FileTimeStore's (the format of the file is unchanged); 1.0.2's is the rule "Windows' wall fields + correctionMs".
    void aJumpIsReadTheSameByTheOlderReaders() {
        for (const bool phone : {true, false}) {
            Rig r;
            r.fs.putDurable(kPath, phone ? timeJson(600000, kT0 + 600000) : timeJson(0));   // the app alone started again
            std::int64_t shown = 0;
            {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                source.read();
                r.clock.setUtc(common::UtcMs{kT0 + 3 * 3600000});
                shown = source.read().utc.ms;
            }
            const QJsonObject o = QJsonDocument::fromJson(r.fs.readAll(kPath).value()).object();
            const QStringList known{QStringLiteral("schema"), QStringLiteral("lastSeenUtcMs"), QStringLiteral("correctionMs"), QStringLiteral("utcOffsetMs"),
                                    QStringLiteral("zoneDiffMs"), QStringLiteral("unconfirmed"), QStringLiteral("perRun"),
                                    QStringLiteral("windowsStartUtcMs")};   // the last one they pass over, and lose when they write
            for (const QString& key : o.keys()) QVERIFY2(known.contains(key), qPrintable(key));
            QCOMPARE(o.value(QStringLiteral("schema")).toInt(), 1);
            const std::int64_t by102 = r.zone().fromWall(r.clock.read().wall).value().utc.ms + std::int64_t(o.value(QStringLiteral("correctionMs")).toDouble());
            QCOMPARE(by102, shown);
            QCOMPARE(o.value(QStringLiteral("unconfirmed")).toBool(), !phone);   // 1.0.2 knows the bit: the plain wall is asked there too
            FileTimeStore again(r.df, kPath);
            QVERIFY(again.load().ok());
            TimeSource next(r.clock, r.zone(), kBuild, again);
            const TimeReading after = next.read();
            QCOMPARE(after.utc.ms, shown);
            QVERIFY(trustOf(after.warnings) == (phone ? TimeTrust::Trusted : TimeTrust::Doubt));
        }
    }

    // A kept difference after a start of Windows: the question is on the disk before the first reading returns, also when the file is read late; and a
    // start of the app alone writes and asks nothing.
    void aKeptDifferenceIsAskedAboutOnTheDiskAtOnce() {
        for (const bool late : {false, true}) {
            for (const bool windowsStarted : {true, false}) {
                Rig r;
                r.clock.advanceMs(windowsStarted ? 60000 : 9 * 3600000);
                const std::int64_t shown = r.clock.nowUtc().ms + 3600000;
                r.fs.putDurable(kPath, timeJson(3600000, shown - (windowsStarted ? 8 * 3600000 : 60000)));
                if (late) r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
                FileTimeStore store(r.df, kPath);
                QCOMPARE(store.load().ok(), !late);
                TimeSource source(r.clock, r.zone(), kBuild, store);
                if (late) {
                    source.read();
                    r.clock.advanceMs(60000);
                    source.read();
                    r.fs.clearFailures();
                    (void)store.load();
                    // what was shown meanwhile was not the file's time, so a late file with a kept difference asks in any case (row 26's rule)
                }
                const bool asked = windowsStarted || late;
                QCOMPARE(source.read().question == TimeQuestion::Confirm, asked);
                if (!late) QCOMPARE(r.fs.readAll(kPath).value().contains("\"unconfirmed\":true"), asked);   // no flush
            }
        }
    }

    // Windows' clock set while the app was closed for minutes: the value on the disk tells it. The value goes out with the answer, with an absorbed set at
    // once (the power is pulled after it), and with the stamp; a file without it, or with an odd one, is judged as before it was kept.
    void theMomentWindowsStartedIsKeptWithTheStamp() {
        const QString key = QStringLiteral("windowsStartUtcMs");
        enum class File { Answered, Absorbed, Stamped, Without, Odd };
        for (const File file : {File::Answered, File::Absorbed, File::Stamped, File::Without, File::Odd}) {
            for (const bool setWhileClosed : {true, false}) {
                Rig r;
                std::int64_t started = kT0;   // the FakeClock's time since boot is 0 at kT0
                r.clock.advanceMs(5 * 3600000);
                {
                    FileTimeStore store(r.df, kPath);
                    QVERIFY(store.load().ok());
                    TimeSource source(r.clock, r.zone(), kBuild, store);
                    source.read();
                    QVERIFY(source.confirmProposal(source.proposeFromPhone(common::plusMs(r.clock.nowUtc(), 3 * 3600000)).id).ok());
                    if (file == File::Absorbed) {
                        r.clock.setUtc(common::plusMs(r.clock.nowUtc(), 3600000));
                        started += 3600000;
                        QVERIFY(source.read().question == TimeQuestion::None);
                    }
                    if (file == File::Stamped) {
                        for (int hour = 0; hour < 200; ++hour) {
                            r.clock.advanceMs(3600000);
                            r.clock.setUtc(common::plusMs(r.clock.nowUtc(), 1000));
                            started += 1000;
                            source.read();
                        }
                        QVERIFY(store.flush().ok());
                    }
                }
                QJsonObject o = QJsonDocument::fromJson(r.fs.readAll(kPath).value()).object();
                QCOMPARE(std::int64_t(o.value(key).toDouble()), started);
                if (file == File::Without) o.remove(key);
                if (file == File::Odd) o.insert(key, QStringLiteral("x"));
                if (file == File::Without || file == File::Odd) r.fs.putDurable(kPath, QJsonDocument(o).toJson(QJsonDocument::Compact));
                r.clock.advanceMs(5 * 60000);
                if (setWhileClosed) r.clock.setUtc(common::plusMs(r.clock.nowUtc(), 5 * 60000));
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, r.zone(), kBuild, store);
                const bool asked = setWhileClosed && file != File::Without && file != File::Odd;
                QCOMPARE(source.read().question == TimeQuestion::Confirm, asked);
                QCOMPARE(r.fs.readAll(kPath).value().contains("\"unconfirmed\":true"), asked);   // no flush
            }
        }
        Rig r;   // a plain time has no use for it
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        source.read();
        QVERIFY(source.acknowledgeClock().ok());
        QVERIFY(!r.fs.readAll(kPath).value().contains("windowsStartUtcMs"));
    }

    void aSetClockQuestionSurvivesARestart() {
        Rig r;
        r.fs.putDurable(kPath, timeJson(0));
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            source.read();
            r.clock.setUtc(common::UtcMs{kT0 + 3600000});
            QVERIFY(source.read().question == TimeQuestion::Confirm);
        }   // the power is pulled: no flush
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QVERIFY(source.read().question == TimeQuestion::Confirm);
    }

    // Item 69: the stamp that follows a corrected place back is on the disk before setZone() returns; on a PC that has saved nothing, not at all.
    void theStampShiftIsOnDiskBeforeSetZoneReturns() {
        for (const bool saved : {true, false}) {
            Rig r;
            if (saved) r.fs.putDurable(kPath, timeJson(0, kT0));
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, r.zone(), kBuild, store);
            source.read();
            if (!saved) QCOMPARE(store.lastSeen()->ms, kT0);
            source.setZone(loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Karachi")).value());   // +3's wall fields read on +5
            QCOMPARE(store.lastSeen()->ms, kT0 - 2 * 3600000);
            if (saved) {
                FileTimeStore next(r.df, kPath);
                QVERIFY(next.load().ok());
                QCOMPARE(next.lastSeen()->ms, kT0 - 2 * 3600000);
            } else {
                QVERIFY(!r.fs.exists(kPath));
            }
        }
    }

    // ---- a time typed at the wall (typedAtWall) ----

    static Zone zoneOf(const char* name) { return loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QLatin1String(name)).value(); }
    static QByteArray typedJson(std::int64_t ms) {
        const QByteArray json = timeJson(ms);
        return json.left(json.size() - 1) + ",\"typedAtWall\":true}";
    }

    void aTypedHourAndACorrectedPlaceAreOnTheDiskAtOnce() {
        Rig r;   // Windows on +3, and up for some hours: every start below is one of the app alone
        r.clock.advanceMs(6 * 3600000);
        common::CivilDateTime wall;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, zoneOf("Asia/Riyadh"), kBuild, store);
            wall = zoneOf("Asia/Riyadh").wallAt(common::plusMs(r.clock.nowUtc(), 7200000));
            wall.second = wall.millisecond = 0;
            const WallEntryAnswer a = source.beginWallEntry(wall);
            QVERIFY(a.ok());
            QVERIFY(source.setTimeAtWall(a.entry.id).ok());
            QVERIFY(r.fs.readAll(kPath).value().contains("\"typedAtWall\":true"));
        }   // no flush
        for (const char* place : {"Asia/Dubai", "Asia/Riyadh"}) {
            {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                TimeSource source(r.clock, zoneOf(qstrcmp(place, "Asia/Dubai") == 0 ? "Asia/Riyadh" : "Asia/Dubai"), kBuild, store);
                source.setZone(zoneOf(place));
            }   // no flush
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource source(r.clock, zoneOf(place), kBuild, store);
            const TimeReading now = source.read();
            QCOMPARE(now.wall.hour * 60 + now.wall.minute, wall.hour * 60 + wall.minute);
            QVERIFY(now.question == TimeQuestion::None);
        }
    }

    void whoTiedTheTimeIsReadFromTheFile() {
        const QByteArray phone = timeJson(600000);
        const QByteArray open = phone.left(phone.size() - 1);
        struct Case { QByteArray json; bool typed; bool asked; };
        const QByteArray plain = timeJson(0);
        for (const Case& c : {Case{phone, false, false}, Case{typedJson(600000), true, false}, Case{open + ",\"typedAtWall\":false}", false, false},
                              Case{open + ",\"typedAtWall\":1}", false, true}, Case{plain.left(plain.size() - 1) + ",\"typedAtWall\":true}", false, true}}) {
            Rig r;
            r.fs.putDurable(kPath, c.json);
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QCOMPARE(store.saved().tiedMs.value_or(0), store.saved().correctionMs);
            QCOMPARE(store.correctionUnconfirmed(), c.asked);
            TimeSource source(r.clock, zoneOf("Asia/Riyadh"), kBuild, store);
            const int hour = source.read().wall.hour;
            source.setZone(zoneOf("Asia/Dubai"));
            if (store.saved().tiedMs) QCOMPARE(source.read().wall.hour, c.typed ? hour : (hour + 1) % 24);
            QCOMPARE(r.fs.readAll(kPath).value().contains("typedAtWall"), c.typed);
        }
    }

    void aPlaceCorrectedWhileTheFileIsLockedKeepsTheQuestion() {
        Rig r;
        r.fs.putDurable(kPath, typedJson(600000));
        r.fs.putDurable(kLastGood, typedJson(600000));
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        FileTimeStore store(r.df, kPath);
        QVERIFY(!store.load().ok());
        TimeSource source(r.clock, zoneOf("Asia/Riyadh"), kBuild, store);
        QVERIFY(source.read().question == TimeQuestion::Confirm);
        source.setZone(zoneOf("Asia/Dubai"));
        r.fs.clearFailures();
        QVERIFY(store.load().ok());   // intact, and the same time as last-good's: but of the place before
        QVERIFY(source.read().question == TimeQuestion::Confirm);
    }
};

QTEST_GUILESS_MAIN(TestIntTimeStore)
#include "test_int_time_store.moc"
