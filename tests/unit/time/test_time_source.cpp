// TimeSource: OS wall clock as truth with UTC from the bundled zone, the fall-back hour, OS offset disagreement, dead CMOS
// (before build / before last seen), and the ruling-12 correction path (ignore < 2 min, reject before build, confirm at the wall).
#include <QtTest>

#include <memory>

#include <optional>
#include <vector>

#include <cstdint>

#include "common/civil_date.h"
#include "common/clock.h"
#include "time/time_source.h"
#include "time/zone.h"

using namespace mithnah;
using namespace mithnah::time;

namespace {

const QString kTzDir = QStringLiteral(MITHNAH_CONTENT_DIR "/tz");

common::UtcMs at(int y, int m, int d, int hh, int mi, int ss = 0) {
    common::CivilDateTime f;
    f.date = common::CivilDate{y, m, d};
    f.hour = hh;
    f.minute = mi;
    f.second = ss;
    return common::utcMsFromUtcFields(f);
}

Zone zone(const char* name) {
    common::Result<Zone> z = loadZone(kTzDir, QLatin1String(name));
    if (!z.ok()) qFatal("load %s", name);
    return std::move(z).value();
}

const common::UtcMs kBuild = at(2026, 12, 1, 0, 0);

/// Confirmed while Windows' zone and the mosque's agreed.
SavedTime tied(std::int64_t ms, bool perRun = false) {
    SavedTime s;
    s.correctionMs = ms;
    s.tiedMs = ms;
    s.zoneDiffMs = 0;
    s.perRun = perRun;
    return s;
}

common::CivilDateTime typed(int y, int m, int d, int hh, int mi) {
    common::CivilDateTime f;
    f.date = common::CivilDate{y, m, d};
    f.hour = hh;
    f.minute = mi;
    return f;
}

std::string codeOf(const common::Status& s) { return s.ok() ? std::string() : s.error().code; }

/// A PC whose time is wrong by an hour, with a time confirmed before: what a refused entry must leave exactly as it was.
struct EntryPc {
    common::FakeClock clock;
    MemoryTimeStore store;
    TimeSource ts;
    explicit EntryPc(common::UtcMs windows = at(2027, 3, 1, 12, 0), const char* zoneName = "Asia/Baghdad", int offset = 10800)
        : clock(windows, offset), ts(clock, zone(zoneName), kBuild, store) {}
    std::uint64_t hold(const common::CivilDateTime& t) {
        const WallEntryAnswer r = ts.beginWallEntry(t);
        return r.ok() ? r.entry.id : 0;
    }
    /// The time is typed at the wall and confirmed. Windows' clock stands at `windows`; the wall is `t` afterwards.
    void type(const common::CivilDateTime& t) {
        (void)ts.read();
        const std::uint64_t id = hold(t);
        QVERIFY(id != 0);
        QVERIFY(ts.setTimeAtWall(id).ok());
        checkWall(t);
    }
    void checkWall(const common::CivilDateTime& t) {
        const common::CivilDateTime w = ts.read().wall;
        QVERIFY(w.date == t.date);
        QCOMPARE(w.hour * 60 + w.minute, t.hour * 60 + t.minute);
    }
};

}  // namespace

class TestTimeSource : public QObject {
    Q_OBJECT

    /// As checkPerRunOfADoubtedCorrection(), for what the reading says before and after the confirmation (ruling 568).
    static void checkLostAtRestartOfADoubtedCorrection(bool byPhone) {
        for (const bool dead : {true, false}) {
            const common::UtcMs windows = dead ? at(2010, 1, 1, 0, 0) : at(2027, 2, 1, 12, 0);
            const common::UtcMs right = at(2027, 3, 1, 12, 0);
            common::FakeClock clock(windows, 10800);
            MemoryTimeStore store;
            store.put(tied(common::diffMs(right, windows)));
            store.reload();
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(!ts.read().lostAtRestart);   // in doubt: it comes back at the next start, with the question
            if (byPhone) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(right).id).ok());
            else QVERIFY(ts.acknowledgeClock().ok());
            QCOMPARE(ts.read().lostAtRestart, dead);
            QVERIFY(ts.acknowledgeClock().ok());   // «نعم» again changes nothing about it
            QCOMPARE(ts.read().lostAtRestart, dead);
            store.reload();
            QCOMPARE(ts.read().utc.ms != right.ms, dead);
        }
    }

    /// A correction of days is in doubt after a restart, and the time shown is right. Confirmed by the phone's agreement or by «نعم».
    static void checkPerRunOfADoubtedCorrection(bool byPhone) {
        for (const bool dead : {true, false}) {
            const common::UtcMs windows = dead ? at(2010, 1, 1, 0, 0) : at(2027, 2, 1, 12, 0);
            const common::UtcMs right = at(2027, 3, 1, 12, 0);
            common::FakeClock clock(windows, 10800);
            MemoryTimeStore store;
            store.put(tied(common::diffMs(right, windows)));
            store.reload();
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
            if (byPhone) {
                const TimeProposal p = ts.proposeFromPhone(right);
                QVERIFY(p.ackOnly);
                QVERIFY(ts.confirmProposal(p.id).ok());
            } else {
                QVERIFY(ts.acknowledgeClock().ok());
            }
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
            store.reload();
            QCOMPARE(store.correctionMs(), dead ? std::int64_t(0) : common::diffMs(right, windows));
        }
    }

    /// What a test of a set clock reads first: the wall at 12:00 in Baghdad, plain (nothing saved) or tied to a phone's time `phoneAhead` past Windows.
    static void startWall(common::FakeClock& clock, TimeSource& ts, bool phone, std::int64_t phoneAhead = common::kMsPerHour) {
        if (phone) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), phoneAhead)).id).ok());
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
        clock.advanceMs(common::kMsPerMinute);
        ts.read();
    }
    static void setBy(common::FakeClock& clock, std::int64_t ms) { clock.setUtc(common::plusMs(clock.nowUtc(), ms)); }

private slots:
    void healthyClockNoWarnings() {
        common::FakeClock clock(at(2026, 12, 11, 21, 30), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, at(2026, 12, 11, 21, 30).ms);
        QCOMPARE(r.wall.date, (common::CivilDate{2026, 12, 12}));
        QCOMPARE(r.wall.hour, 0);
        QCOMPARE(r.zoneOffsetSeconds, 10800);
        QCOMPARE(r.warnings, unsigned(kTimeWarningNone));
        QVERIFY(store.lastSeen().has_value());
        QCOMPARE(store.lastSeen()->ms, r.utc.ms);
    }

    void utcComesFromWallNotFromOsUtc() {
        // Windows shows 12:00 with a +2 offset, but the mosque is in Baghdad (+3 all year): the wall is the truth, so UTC is
        // 09:00Z (not the OS's 10:00Z), and the disagreement is reported.
        common::FakeClock clock(at(2026, 12, 11, 10, 0), 7200);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeReading r = ts.read();
        QCOMPARE(r.osWall.hour, 12);
        QCOMPARE(r.utc.ms, at(2026, 12, 11, 9, 0).ms);
        QCOMPARE(r.wall.hour, 12);
        QVERIFY(r.warnings & kTimeWarningOsOffsetDisagrees);
        QVERIFY(!(r.warnings & kTimeWarningBeforeBuild));
    }

    void stalePCRulesDisagreeOnlyAroundTheChange() {
        // A Windows 7 PC without updates still applying US DST (-4) while the bundled New York rules say -5 is caught.
        common::FakeClock clock(at(2026, 12, 11, 15, 0), -14400);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("America/New_York"), kBuild, store);
        QVERIFY(ts.read().warnings & kTimeWarningOsOffsetDisagrees);
        clock.setOsOffsetSeconds(-18000);
        QCOMPARE(ts.read().warnings & kTimeWarningOsOffsetDisagrees, 0u);
    }

    void fallBackHourDoesNotRunBackwards() {
        // A correctly configured PC crosses the New York fall-back (2026-11-01 06:00Z). The repeated hour 01:00-02:00 must map
        // to increasing UTC, with no false "earlier than last seen" or offset warning.
        common::FakeClock clock(at(2026, 11, 1, 4, 30), -14400);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("America/New_York"), at(2026, 10, 1, 0, 0), store);
        std::int64_t prev = INT64_MIN;
        for (int minute = 0; minute <= 180; minute += 5) {
            const common::UtcMs now = common::plusMs(at(2026, 11, 1, 4, 30), minute * common::kMsPerMinute);
            clock.setUtc(now);
            clock.setOsOffsetSeconds(now < at(2026, 11, 1, 6, 0) ? -14400 : -18000);
            const TimeReading r = ts.read();
            QCOMPARE(r.utc.ms, now.ms);
            QVERIFY(r.utc.ms > prev);
            prev = r.utc.ms;
            QVERIFY2(r.warnings == kTimeWarningNone, qPrintable(QString::number(minute)));
        }
    }

    void deadCmosBeforeBuild() {
        // CMOS battery died: the PC booted at 2010-01-01.
        common::FakeClock clock(at(2010, 1, 1, 0, 5), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeReading r = ts.read();
        QVERIFY(r.warnings & kTimeWarningBeforeBuild);
        QVERIFY(!store.lastSeen().has_value());  // a suspect clock never writes the stamp
    }

    void deadCmosBeforeLastSeen() {
        common::FakeClock clock(at(2027, 6, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
        const std::int64_t stamp = store.lastSeen()->ms;
        // Throttled: a read 1 minute later does not write.
        clock.advanceMs(common::kMsPerMinute);
        ts.read();
        QCOMPARE(store.lastSeenWrites, 1);
        // The next start finds the clock fallen back to a date after the build but before the last-seen stamp. (Within one run that is a set clock,
        // asked about by itself: aClockSetBelowTheBuildOnAPlainWallIsUnsetThenAsked and aStepOfTenMinutesOnAPlainWallAsksOnce.)
        clock.setUtc(at(2027, 1, 1, 0, 0));
        {
            TimeSource start(clock, zone("Asia/Baghdad"), kBuild, store);
            const TimeReading r = start.read();
            QVERIFY(r.warnings & kTimeWarningBeforeLastSeen);
            QVERIFY(!(r.warnings & kTimeWarningBeforeBuild));
            QCOMPARE(store.lastSeen()->ms, stamp);
        }
        // A small step back (Windows time sync by a few minutes) is tolerated.
        clock.setUtc(common::plusMs(common::UtcMs{stamp}, -3 * common::kMsPerMinute));
        TimeSource next(clock, zone("Asia/Baghdad"), kBuild, store);
        QCOMPARE(next.read().warnings & kTimeWarningBeforeLastSeen, 0u);
        // After 10 minutes of normal running the stamp moves forward.
        clock.advanceMs(14 * common::kMsPerMinute);
        next.read();
        QCOMPARE(store.lastSeen()->ms, stamp + 11 * common::kMsPerMinute);
    }

    void correctionIgnoredUnderTwoMinutes() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        for (const std::int64_t d : {0LL, 119999LL, -119999LL}) {
            const TimeProposal p = ts.proposeFromPhone(common::plusMs(clock.nowUtc(), d));
            QCOMPARE(int(p.outcome), int(ProposalOutcome::IgnoredSmall));
            QVERIFY(!ts.hasPendingProposal());
        }
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 120000)).outcome), int(ProposalOutcome::NeedsConfirmation));
        QCOMPARE(store.correctionMs(), std::int64_t(0));  // never applied by itself
    }

    void correctionRejectedBeforeBuildOrOutOfRange() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QCOMPARE(int(ts.proposeFromPhone(at(2025, 1, 1, 0, 0)).outcome), int(ProposalOutcome::RejectedBeforeBuild));
        QCOMPARE(int(ts.proposeFromPhone(common::UtcMs{INT64_MAX}).outcome), int(ProposalOutcome::RejectedOutOfRange));
        QCOMPARE(int(ts.proposeFromPhone(common::UtcMs{INT64_MIN}).outcome), int(ProposalOutcome::RejectedBeforeBuild));
        QCOMPARE(int(ts.proposeFromPhone(at(9000, 1, 1, 0, 0)).outcome), int(ProposalOutcome::RejectedOutOfRange));
        QVERIFY(!ts.hasPendingProposal());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
    }

    void correctionAppliesOnlyAfterWallConfirmation() {
        // Dead CMOS: the PC says 2010; the phone says 2027-03-01 15:00 Baghdad.
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.read().warnings & kTimeWarningBeforeBuild);
        const common::UtcMs phone = at(2027, 3, 1, 12, 0);
        const TimeProposal p = ts.proposeFromPhone(phone);
        QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
        QCOMPARE(p.proposedWall.date, (common::CivilDate{2027, 3, 1}));
        QCOMPARE(p.proposedWall.hour, 15);
        QCOMPARE(p.deltaMs, phone.ms - at(2010, 1, 1, 0, 0).ms);
        // Pending changes nothing.
        QVERIFY(ts.read().warnings & kTimeWarningBeforeBuild);
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        // Wrong id, then the right one.
        QCOMPARE(QString::fromStdString(ts.confirmProposal(p.id + 1).error().code), QStringLiteral("time.proposal_mismatch"));
        clock.advanceMs(30 * common::kMsPerSecond);  // the operator walks to the wall
        QVERIFY(ts.confirmProposal(p.id).ok());
        QCOMPARE(store.correctionMs(), p.deltaMs);
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, phone.ms + 30 * common::kMsPerSecond);
        QCOMPARE(r.wall.hour, 15);
        QCOMPARE(r.correctionMs, p.deltaMs);
        QCOMPARE(r.warnings, unsigned(kTimeWarningNone));
        QCOMPARE(QString::fromStdString(ts.confirmProposal(p.id).error().code), QStringLiteral("time.no_pending_proposal"));
    }

    void correctionCanMoveBackAndResetsLastSeen() {
        // The PC ran far in the future (2031); the stamp was poisoned. Confirming a phone time brings it back and resets the stamp.
        common::FakeClock clock(at(2031, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        QCOMPARE(store.lastSeen()->ms, at(2031, 1, 1, 0, 0).ms);
        const TimeProposal p = ts.proposeFromPhone(at(2027, 1, 1, 0, 0));
        QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
        QVERIFY(p.deltaMs < 0);
        QVERIFY(ts.confirmProposal(p.id).ok());
        QCOMPARE(store.lastSeen()->ms, at(2027, 1, 1, 0, 0).ms);
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
    }

    void proposalExpiresAndStoreFailureChangesNothing() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 13, 0));
        clock.advanceMs(TimeSource::kProposalLifetimeMs + 1);
        QCOMPARE(QString::fromStdString(ts.confirmProposal(p.id).error().code), QStringLiteral("time.proposal_expired"));
        QVERIFY(!ts.hasPendingProposal());
        QCOMPARE(store.correctionMs(), std::int64_t(0));

        // The expired proposal counts as declined: within 10 minutes no proposal re-prompts (README 4.3), it is "suppressed".
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome), int(ProposalOutcome::Suppressed));

        clock.advanceMs(TimeSource::kDeclineQuietMs + 1);
        p = ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 2 * common::kMsPerHour));
        QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
        store.failWrites = true;
        QCOMPARE(QString::fromStdString(ts.confirmProposal(p.id).error().code), QStringLiteral("store.write_failed"));
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        QVERIFY(ts.hasPendingProposal());
        store.failWrites = false;
        QVERIFY(ts.confirmProposal(p.id).ok());
        QCOMPARE(store.correctionMs(), 2 * common::kMsPerHour);

        // A newer proposal replaces the pending one; discard clears it.
        const TimeProposal a = ts.proposeFromPhone(common::plusMs(ts.read().utc, 10 * common::kMsPerMinute));
        const TimeProposal b = ts.proposeFromPhone(common::plusMs(ts.read().utc, 20 * common::kMsPerMinute));
        QVERIFY(a.id != b.id);
        QCOMPARE(QString::fromStdString(ts.confirmProposal(a.id).error().code), QStringLiteral("time.proposal_mismatch"));
        ts.discardProposal();
        QCOMPARE(QString::fromStdString(ts.confirmProposal(b.id).error().code), QStringLiteral("time.no_pending_proposal"));
        QCOMPARE(store.correctionMs(), 2 * common::kMsPerHour);
    }

    // Protocol README 4.3 point 4 ("no nagging"): for 10 min after a proposal is declined or times out, EVERY time.sync whose
    // difference is 2 minutes or more is answered "suppressed", whatever time it proposes and from whichever device; the panel is
    // not shown. A difference under 2 minutes stays "ignored". Phase 2 review B1/B2, Phase 3 rulings 5 and 6.
    void declineSuppressesEveryLargeProposalForTenMinutes() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const auto phoneAhead = [&](std::int64_t ms) { return common::plusMs(clock.nowUtc(), ms); };
        QCOMPARE(int(ts.proposeFromPhone(phoneAhead(common::kMsPerHour)).outcome), int(ProposalOutcome::NeedsConfirmation));
        ts.discardProposal();
        QVERIFY(!ts.hasPendingProposal());
        clock.advanceMs(5 * common::kMsPerMinute);
        // the same phone clock (+1 min jitter): suppressed
        TimeProposal p = ts.proposeFromPhone(phoneAhead(common::kMsPerHour + common::kMsPerMinute));
        QCOMPARE(int(p.outcome), int(ProposalOutcome::Suppressed));
        QCOMPARE(p.deltaMs, common::kMsPerHour + common::kMsPerMinute);
        QCOMPARE(p.id, std::uint64_t(0));
        // a clearly different time (a stolen token cycling through times): suppressed too, and nothing becomes pending
        for (const std::int64_t ahead : {3 * common::kMsPerHour, 5 * common::kMsPerHour, -7 * common::kMsPerHour, 2 * common::kMsPerMinute,
                                        -2 * common::kMsPerMinute}) {
            p = ts.proposeFromPhone(phoneAhead(ahead));
            QCOMPARE(int(p.outcome), int(ProposalOutcome::Suppressed));
            QCOMPARE(p.deltaMs, ahead);
            QVERIFY(!ts.hasPendingProposal());
        }
        // under 2 minutes it is still "ignored", window or not
        QCOMPARE(int(ts.proposeFromPhone(phoneAhead(2 * common::kMsPerMinute - 1)).outcome), int(ProposalOutcome::IgnoredSmall));
        QCOMPARE(int(ts.proposeFromPhone(phoneAhead(-(2 * common::kMsPerMinute - 1))).outcome), int(ProposalOutcome::IgnoredSmall));
        // before the build date is still refused first
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(kBuild, -1)).outcome), int(ProposalOutcome::RejectedBeforeBuild));
        // window edges: exactly 10 min after the decline still suppressed, 1 ms later a proposal prompts again
        clock.advanceMs(5 * common::kMsPerMinute);
        QCOMPARE(int(ts.proposeFromPhone(phoneAhead(3 * common::kMsPerHour)).outcome), int(ProposalOutcome::Suppressed));
        clock.advanceMs(1);
        p = ts.proposeFromPhone(phoneAhead(3 * common::kMsPerHour));
        QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
        QVERIFY(p.id != 0);
        QCOMPARE(store.correctionMs(), std::int64_t(0));
    }

    // README 4.3: "60 s without a key press" is a decline, even when the app never calls discardProposal (review N2): the next
    // time.sync after the panel's lifetime finds the stale proposal, treats it as timed out at receipt + 60 s, and is suppressed.
    void unansweredProposalTimesOutIntoTheQuietWindow() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome), int(ProposalOutcome::NeedsConfirmation));
        // within the 60 s a new proposal replaces the pending one (README 4.3 "at most one pending proposal")
        clock.advanceMs(TimeSource::kProposalLifetimeMs);
        const TimeProposal replaced = ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 2 * common::kMsPerHour));
        QCOMPARE(int(replaced.outcome), int(ProposalOutcome::NeedsConfirmation));
        // 60 s + 1 ms after the replacement arrived: it timed out
        clock.advanceMs(TimeSource::kProposalLifetimeMs + 1);
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 4 * common::kMsPerHour)).outcome), int(ProposalOutcome::Suppressed));
        QVERIFY(!ts.hasPendingProposal());
        QCOMPARE(QString::fromStdString(ts.confirmProposal(replaced.id).error().code), QStringLiteral("time.no_pending_proposal"));
        // the window runs from the timeout (receipt + 60 s), not from this later message: 10 min after the message (10 min + 1 ms
        // after the timeout) a proposal prompts again
        clock.advanceMs(TimeSource::kDeclineQuietMs);
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 4 * common::kMsPerHour)).outcome), int(ProposalOutcome::NeedsConfirmation));
        QCOMPARE(store.correctionMs(), std::int64_t(0));
    }

    // Ruling 7: the wall's own acknowledgement ends the quiet window (the operator is at the wall and has just stated the time).
    void acknowledgeClockClearsDeclinedState() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome), int(ProposalOutcome::NeedsConfirmation));
        ts.discardProposal();
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome), int(ProposalOutcome::Suppressed));
        QVERIFY(ts.acknowledgeClock().ok());
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome), int(ProposalOutcome::NeedsConfirmation));
        // and a confirmed proposal clears it as before
        ts.discardProposal();
        QCOMPARE(int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome), int(ProposalOutcome::Suppressed));
    }

    void acknowledgeClearsLatchedLastSeenWarning() {
        // Windows ran at 2031 and the stamp was written; the caretaker then fixed the Windows clock by hand. Every reading is now
        // "before last seen". A phone that agrees can only ask at the wall (M-G5 R-b); the wall's own acknowledgement clears it too.
        common::FakeClock clock(at(2031, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        clock.setUtc(at(2027, 3, 1, 12, 0));
        QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);
        QCOMPARE(int(ts.proposeFromPhone(clock.nowUtc()).outcome), int(ProposalOutcome::NeedsConfirmation));
        QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);
        QVERIFY(ts.acknowledgeClock().ok());
        QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 12, 0).ms);
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
    }

    void restartKeepsConfirmedCorrection() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        {
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 12, 7));
            QVERIFY(ts.confirmProposal(p.id).ok());
        }
        TimeSource again(clock, zone("Asia/Baghdad"), kBuild, store);  // the app restarted, same persisted store
        clock.advanceMs(common::kMsPerHour);
        const TimeReading r = again.read();
        QCOMPARE(r.correctionMs, 7 * common::kMsPerMinute);
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 13, 7).ms);
        QCOMPARE(r.warnings, unsigned(kTimeWarningNone));
    }

    void deadCmosRebootAfterCorrectionIsDetected() {
        // Dead battery: corrected from the phone, ran an hour, then a power cut resets the PC clock to the same 2010 boot time.
        // The correction belonged to that run (M-G5 R-c): it is gone, and the date before the build is shown for what it is, instead of a time 1 h
        // stale that only the stamp could question.
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 12, 0));
        QVERIFY(ts.confirmProposal(p.id).ok());
        for (int i = 0; i < 6; ++i) {
            clock.advanceMs(11 * common::kMsPerMinute);
            QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
        }
        clock.setUtc(at(2010, 1, 1, 0, 0));  // power cut, CMOS reset
        store.reload();
        TimeSource rebooted(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeReading r = rebooted.read();
        QVERIFY(r.warnings & kTimeWarningBeforeBuild);
        QCOMPARE(r.correctionMs, std::int64_t(0));
        QCOMPARE(r.utc.ms, at(2010, 1, 1, 0, 0).ms);
    }

    // ---- M-G5 Phase 1: the interface -----------------------------------------------------------------------------------------------

    // The store that tests run on must not drop the correction the real one saves (plan F5).
    void confirmedCorrectionSurvivesInMemoryStore() {
        MemoryTimeStore store;
        QVERIFY(store.confirmTime(tied(3600000), at(2027, 3, 1, 12, 0)).ok());
        QCOMPARE(store.correctionMs(), std::int64_t(3600000));
        QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 12, 0).ms);
        store.failWrites = true;
        QVERIFY(!store.confirmTime(tied(5), at(2028, 1, 1, 0, 0)).ok());
        QCOMPARE(store.correctionMs(), std::int64_t(3600000));
        QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 12, 0).ms);
    }

    void whatASavedCorrectionIsWorthAtTheNextStart() {
        struct Case { std::int64_t saved; bool perRun; std::int64_t ms; bool unconfirmed; };
        for (const Case& c : {Case{0, false, 0, false}, Case{common::kMsPerDay - 1, false, common::kMsPerDay - 1, false},
                              Case{1 - common::kMsPerDay, false, 1 - common::kMsPerDay, false}, Case{common::kMsPerDay, false, common::kMsPerDay, true},
                              Case{-common::kMsPerDay, false, -common::kMsPerDay, true}, Case{INT64_MIN, false, INT64_MIN, true},
                              Case{common::kMsPerHour, true, 0, true}, Case{6000 * common::kMsPerDay, true, 0, true}}) {
            const SavedTime got = afterReload(tied(c.saved, c.perRun));
            QCOMPARE(got.correctionMs, c.ms);
            QCOMPARE(got.tiedMs.has_value(), !c.perRun);   // a dropped time leaves nothing of itself
            QCOMPARE(got.zoneDiffMs.has_value(), !c.perRun);
            QCOMPARE(got.unconfirmed, c.unconfirmed);
            QVERIFY(!got.perRun);
        }
        SavedTime old;   // of 1.0.0-1.0.2: any correction in it is asked about, none is not
        QVERIFY(!afterReload(old).unconfirmed);
        old.correctionMs = common::kMsPerMinute;
        QVERIFY(afterReload(old).unconfirmed);
        QCOMPARE(afterReload(old).correctionMs, std::int64_t(common::kMsPerMinute));
        SavedTime marked = tied(common::kMsPerHour);
        marked.askNextStart = true;
        QVERIFY(afterReload(marked).unconfirmed);
        QVERIFY(!afterReload(marked).askNextStart);
    }

    void useWindowsTimeDropsTheCorrectionAndConfirms() {
        // Windows was 3 hours behind and the phone corrected it; then somebody set Windows, 5 minutes past the right time. The set is absorbed (the
        // wall stays on the phone's time, M-J plan 2.4) and Windows' time stands beside it; the operator takes Windows' time.
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 15, 0));
        QVERIFY(ts.confirmProposal(p.id).ok());
        clock.advanceMs(common::kMsPerMinute);
        clock.setUtc(at(2027, 3, 1, 15, 6));
        QCOMPARE(ts.read().utc.ms, at(2027, 3, 1, 15, 1).ms);
        QCOMPARE(ts.read().correctionMs, -5 * common::kMsPerMinute);
        QVERIFY(ts.read().windowsWall.has_value());
        store.failWrites = true;   // refused by the disk: everything as before
        QVERIFY(!ts.useWindowsTime().ok());
        QCOMPARE(ts.read().correctionMs, -5 * common::kMsPerMinute);
        store.failWrites = false;
        QVERIFY(ts.useWindowsTime().ok());
        const TimeReading r = ts.read();
        QCOMPARE(r.correctionMs, std::int64_t(0));
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 15, 6).ms);
        QCOMPARE(r.warnings, unsigned(kTimeWarningNone));   // the stamp came back with it: no "before last seen"
    }

    void useWindowsTimeRefusedBeforeBuild() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 12, 0));
        QVERIFY(ts.confirmProposal(p.id).ok());
        const std::int64_t stamp = store.lastSeen()->ms;
        QCOMPARE(QString::fromStdString(ts.useWindowsTime().error().code), QStringLiteral("time.clock_before_build"));
        QCOMPARE(ts.read().correctionMs, p.deltaMs);
        QCOMPARE(store.lastSeen()->ms, stamp);
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
    }

    // ---- M-G5 Phase 1: a time in Doubt, the stamp, the quiet window ------------------------------------------------------------------

    void phoneAgreeingWithDoubtedWallNeedsWallConfirmation() {
        for (const bool lostCorrection : {false, true}) {   // the two ways into Doubt
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            if (lostCorrection) {
                QVERIFY(store.confirmTime(tied(-common::kMsPerDay), at(2027, 2, 1, 0, 0)).ok());
                store.reload();
            } else {
                QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());
            }
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const common::UtcMs shown = ts.read().utc;
            QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);
            for (const std::int64_t d : {0LL, 119999LL, -119999LL}) {
                const TimeProposal p = ts.proposeFromPhone(common::plusMs(shown, d));
                QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
                QVERIFY(p.ackOnly);
                QVERIFY(p.id != 0);
                QCOMPARE(p.deltaMs, std::int64_t(d));
            }
            QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);   // the phone alone changes nothing
            // from 2 minutes on it is a correction, as ever
            const TimeProposal p = ts.proposeFromPhone(common::plusMs(shown, TimeSource::kIgnoreBelowMs));
            QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
            QVERIFY(!p.ackOnly);
        }
    }

    // «نعم» that cannot be saved confirms nothing: the question is still up, and so is the phone's proposal, or the quiet time after a declined one.
    void aYesThatIsNotSavedLeavesTheProposalAsItWas() {
        for (const bool declined : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());   // in doubt
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const common::UtcMs phone = at(2027, 3, 1, 13, 0);
            const TimeProposal p = ts.proposeFromPhone(phone);
            if (declined) ts.discardProposal();
            store.failWrites = true;
            QVERIFY(!ts.acknowledgeClock().ok());
            store.failWrites = false;
            QVERIFY(ts.read().question == TimeQuestion::Confirm);
            QCOMPARE(ts.hasPendingProposal(), !declined);
            if (declined) {
                QCOMPARE(int(ts.proposeFromPhone(phone).outcome), int(ProposalOutcome::Suppressed));
                QVERIFY(ts.acknowledgeClock().ok());
                QCOMPARE(int(ts.proposeFromPhone(phone).outcome), int(ProposalOutcome::NeedsConfirmation));   // a saved one ends it
            } else {
                QVERIFY(ts.confirmProposal(p.id).ok());
                QCOMPARE(ts.read().utc.ms, phone.ms);
            }
        }
    }

    void ackOnlyConfirmKeepsCorrectionAndClearsDoubt() {
        common::FakeClock clock(at(2027, 3, 5, 12, 0), 10800);
        MemoryTimeStore store;
        const std::int64_t correction = -4 * common::kMsPerDay;   // Windows is 4 days ahead
        QVERIFY(store.confirmTime(tied(correction), at(2027, 3, 1, 11, 0)).ok());
        store.reload();
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.read().warnings & kTimeWarningCorrectionUnconfirmed);
        const TimeProposal p = ts.proposeFromPhone(common::plusMs(at(2027, 3, 1, 12, 0), 90000));
        QVERIFY(p.ackOnly);
        clock.advanceMs(20 * common::kMsPerSecond);
        store.failWrites = true;   // the disk refuses: the question stays, and so does the proposal
        QVERIFY(!ts.confirmProposal(p.id).ok());
        QVERIFY(ts.hasPendingProposal());
        QVERIFY(ts.read().warnings & kTimeWarningCorrectionUnconfirmed);
        store.failWrites = false;
        QVERIFY(ts.confirmProposal(p.id).ok());
        QVERIFY(!ts.hasPendingProposal());
        const TimeReading r = ts.read();
        QCOMPARE(r.correctionMs, correction);   // not moved by the phone's 90 seconds
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 0).ms + 20 * common::kMsPerSecond);
        QCOMPARE(r.warnings, unsigned(kTimeWarningNone));
        // trusted again: the same agreement is nothing to ask about
        QCOMPARE(int(ts.proposeFromPhone(r.utc).outcome), int(ProposalOutcome::IgnoredSmall));
    }

    void anAckOnlyProposalExpiresAndIsSuppressedLikeAnyOther() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeProposal p = ts.proposeFromPhone(clock.nowUtc());
        QVERIFY(p.ackOnly);
        clock.advanceMs(TimeSource::kProposalLifetimeMs + 1);
        QCOMPARE(QString::fromStdString(ts.confirmProposal(p.id).error().code), QStringLiteral("time.proposal_expired"));
        QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);
        QCOMPARE(int(ts.proposeFromPhone(clock.nowUtc()).outcome), int(ProposalOutcome::Suppressed));   // a stolen token cannot keep the panel up
    }

    void ackBeforeBuildIsRefusedAndKeepsTheStamp() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        clock.setUtc(at(2010, 1, 1, 0, 0));
        const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 12, 5));
        QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
        const common::Status refused = ts.acknowledgeClock();
        QVERIFY(!refused.ok());
        QCOMPARE(QString::fromStdString(refused.error().code), QStringLiteral("time.clock_before_build"));
        QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 12, 0).ms);
        QVERIFY(ts.read().warnings & kTimeWarningBeforeBuild);
        QVERIFY(ts.confirmProposal(p.id).ok());   // the one way out, the phone's time, is still open
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
    }

    // Ruling 546: "for this run only" is a property of the write (Windows' own time is before the build), not of the caller. One test per caller;
    // each looks at what the next start finds: nothing after a dead battery, the correction itself after a sound clock.
    void perRunFollowsWindowsTimeForAPhoneTimeConfirmedAtTheWall() {
        for (const bool dead : {true, false}) {
            common::FakeClock clock(dead ? at(2010, 1, 1, 0, 0) : at(2027, 3, 1, 11, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 12, 0));
            QVERIFY(!p.ackOnly);
            QVERIFY(ts.confirmProposal(p.id).ok());
            QCOMPARE(ts.read().utc.ms, at(2027, 3, 1, 12, 0).ms);
            store.reload();
            QCOMPARE(store.correctionMs(), dead ? std::int64_t(0) : common::kMsPerHour);
        }
    }

    void perRunFollowsWindowsTimeForAnAckOnlyProposal() { checkPerRunOfADoubtedCorrection(true); }
    void perRunFollowsWindowsTimeForTheOperatorsYes() { checkPerRunOfADoubtedCorrection(false); }

    void perRunIsNeverSetByUseWindowsTime() {
        // It needs no flag of its own: before the build it refuses, after it the correction is 0. A perRun mark left by an earlier write goes.
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        QVERIFY(store.onlyThisRun());
        QVERIFY(!ts.useWindowsTime().ok());
        QVERIFY(store.onlyThisRun());   // refused: nothing changed
        clock.setUtc(at(2027, 3, 1, 12, 0));
        QVERIFY(ts.useWindowsTime().ok());
        QVERIFY(!store.onlyThisRun());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
    }

    // Ruling 568: the reading says itself whether a restart of the app would lose the time. One test for each way to get there; each ends with the
    // restart, so the answer is held against what really happens.
    void aPhoneTimeOverADeadBatteryIsLostAtARestart() {
        for (const bool dead : {true, false}) {
            common::FakeClock clock(dead ? at(2010, 1, 1, 0, 0) : at(2027, 3, 1, 11, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(!ts.read().lostAtRestart);   // nothing confirmed, nothing to lose
            const TimeProposal p = ts.proposeFromPhone(at(2027, 3, 1, 12, 0));
            QVERIFY(!ts.read().lostAtRestart);   // asked, not answered
            QVERIFY(ts.confirmProposal(p.id).ok());
            const TimeReading confirmed = ts.read();
            QCOMPARE(confirmed.lostAtRestart, dead);
            QVERIFY(trustOf(confirmed.warnings) == TimeTrust::Trusted);   // and no warning: the time is right
            store.reload();
            const TimeReading after = ts.read();
            QCOMPARE(after.utc.ms != confirmed.utc.ms, dead);
            QVERIFY(!after.lostAtRestart);   // it is lost already
        }
    }

    void aDoubtedTimeThePhoneAgreesWithIsLostAtARestart() { checkLostAtRestartOfADoubtedCorrection(true); }
    void aDoubtedTimeConfirmedByTheOperatorIsLostAtARestart() { checkLostAtRestartOfADoubtedCorrection(false); }

    void theTimeIsNoLongerLostAtARestartOnceWindowsIsRight() {
        for (const bool byPhone : {true, false}) {
            common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
            QVERIFY(ts.read().lostAtRestart);
            QVERIFY(!ts.useWindowsTime().ok());   // refused before the build: nothing changed
            store.failWrites = true;
            clock.setUtc(at(2027, 3, 1, 12, 0));
            QVERIFY(!ts.useWindowsTime().ok());   // not saved, so the question stays; the old correction has ended all the same (ruling 613)
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
            QVERIFY(!ts.read().lostAtRestart);
            store.failWrites = false;
            if (byPhone) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
            else QVERIFY(ts.useWindowsTime().ok());
            const TimeReading r = ts.read();
            QVERIFY(!r.lostAtRestart);
            QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 0).ms);
            store.reload();
            QCOMPARE(ts.read().utc.ms, r.utc.ms);
        }
    }

    // Ruling 613: a correction confirmed over a Windows before the build ends when somebody sets Windows' clock, and not when that clock ticks on.
    void aPerRunCorrectionOutlivesATickPastTheBuild() {
        common::FakeClock clock(common::plusMs(kBuild, -common::kMsPerHour), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const common::UtcMs phone = at(2027, 3, 1, 12, 0);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(phone).id).ok());
        for (const std::int64_t step : {common::kMsPerHour - 1, std::int64_t(1), common::kMsPerHour, common::kMsPerDay}) {   // up to the build, at it, past it
            clock.advanceMs(step);
            const TimeReading r = ts.read();
            QCOMPARE(common::diffMs(r.utc, phone), common::diffMs(clock.nowUtc(), common::plusMs(kBuild, -common::kMsPerHour)));
            QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
            QVERIFY(r.lostAtRestart);
        }
        store.reload();   // the next start drops it and asks (ruling 588)
        QCOMPARE(ts.read().utc.ms, clock.nowUtc().ms);
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
    }

    void aPerRunCorrectionEndsWhenSomebodySetsWindows() {
        struct Case { common::UtcMs setTo; TimeTrust trust; bool ends; };
        const common::UtcMs windows = at(2010, 1, 1, 3, 0);
        const common::UtcMs phone = at(2027, 3, 1, 12, 0);
        const std::int64_t limit = 2 * common::kMsPerMinute;
        for (const Case& c : {Case{at(2010, 1, 1, 12, 0), TimeTrust::Unset, true},      // only the hour
                              Case{at(2015, 3, 1, 12, 0), TimeTrust::Unset, true},      // a year, but the wrong one
                              Case{at(2027, 3, 1, 12, 0), TimeTrust::Doubt, true},      // everything
                              Case{at(2009, 1, 1, 0, 0), TimeTrust::Unset, true},       // backwards
                              Case{common::plusMs(windows, limit), TimeTrust::Unset, true},
                              Case{common::plusMs(windows, -limit), TimeTrust::Unset, true},
                              Case{common::plusMs(windows, limit - 1), TimeTrust::Trusted, false},
                              Case{common::plusMs(windows, 1 - limit), TimeTrust::Trusted, false}}) {
            common::FakeClock clock(windows, 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(phone).id).ok());
            QVERIFY(ts.read().lostAtRestart);
            clock.setUtc(c.setTo);
            const TimeReading r = ts.read();
            QVERIFY(trustOf(r.warnings) == c.trust);
            QCOMPARE(r.utc.ms, c.ends ? c.setTo.ms : phone.ms + common::diffMs(c.setTo, windows));
            QCOMPARE(r.lostAtRestart, !c.ends);
            QCOMPARE(store.correctionUnconfirmed(), c.ends);   // and never silently
        }
    }

    void aMoveIsSeenBetweenTwoReadingsHoweverLongApart() {
        // Two clocks drifting apart by a minute a day are not a move; a clock set between two readings a day apart is one.
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        for (int day = 0; day < 10; ++day) {
            clock.advanceMs(common::kMsPerDay);
            clock.setUtc(common::plusMs(clock.nowUtc(), common::kMsPerMinute));
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
        }
        clock.advanceMs(common::kMsPerDay);
        clock.setUtc(common::plusMs(clock.nowUtc(), common::kMsPerHour));
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Unset);
    }

    void theFirstReadingOfARunEndsNoPerRunCorrection() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        QVERIFY(store.confirmTime(tied(common::diffMs(at(2027, 3, 1, 12, 0), clock.nowUtc()), true), at(2027, 3, 1, 12, 0)).ok());
        clock.advanceMs(common::kMsPerDay);
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QCOMPARE(ts.read().utc.ms, at(2027, 3, 2, 12, 0).ms);
        QVERIFY(store.onlyThisRun());
    }

    // aSetClockEndsNothingButAPerRunCorrection is replaced by the tests of a set clock (M-J plan, the case table): a set under a phone's time is
    // absorbed now, and a plain wall moved 10 minutes or more is asked about.

    void aQuestionFromThePhoneOutlivesTheRepairOfWindows() {
        // The phone asks while the old correction is in force; Windows is set right before the answer. The answer is still the phone's time.
        for (const std::int64_t off : {std::int64_t(0), -common::kMsPerHour}) {   // how Windows was set: right, or an hour behind
            common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 11, 0)).id).ok());
            const common::UtcMs phone = at(2027, 3, 1, 12, 0);
            const TimeProposal p = ts.proposeFromPhone(phone);
            QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
            clock.setUtc(common::plusMs(phone, off));
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
            QVERIFY(ts.hasPendingProposal());
            QVERIFY(ts.confirmProposal(p.id).ok());
            const TimeReading r = ts.read();
            QCOMPARE(r.utc.ms, phone.ms);
            QCOMPARE(r.correctionMs, -off);
            QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
            QVERIFY(!r.lostAtRestart);
        }
    }

    void zoneMismatchNeverMovesTheStamp() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        const std::int64_t stamp = store.lastSeen()->ms;
        clock.setOsOffsetSeconds(18000);   // Windows moved to another zone
        clock.advanceMs(common::kMsPerHour);
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningOsOffsetDisagrees));
        QCOMPARE(store.lastSeen()->ms, stamp);
        clock.setOsOffsetSeconds(10800);
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);   // the wall has moved with Windows: asked first (ruling 598)
        QCOMPARE(store.lastSeen()->ms, stamp);
        QVERIFY(ts.acknowledgeClock().ok());
        QCOMPARE(ts.read().warnings, unsigned(kTimeWarningNone));
        QCOMPARE(store.lastSeen()->ms, stamp + common::kMsPerHour);
    }

    void zoneFixAfterAheadMismatchIsAskedAboutForTheChangeAndNotForTheStamp() {
        // Windows on +5 in Baghdad shows a wall 2 hours ahead. Somebody fixes the zone: the time goes back 2 hours and is right.
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 18000);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        for (int i = 0; i < 6; ++i) {
            QCOMPARE(ts.read().warnings, unsigned(kTimeWarningOsOffsetDisagrees));
            clock.advanceMs(11 * common::kMsPerMinute);
        }
        clock.setOsOffsetSeconds(10800);
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, clock.nowUtc().ms);
        QVERIFY(r.question == TimeQuestion::ZoneChanged);
        QVERIFY(!store.lastSeen());   // the mismatch left no stamp that calls the right time old
    }

    // Windows is on +5 in Baghdad (its UTC is right, its wall is 2 hours ahead); the operator confirms the time while the zone warning is up, so the
    // stamp goes 2 hours ahead. Once somebody fixes the zone the time is right, and the stamp calls it old. That doubt and the question of the
    // changed zone (ruling 598) are ONE question, and one answer ends both.
    void aStampConfirmedUnderAZoneWarningAsksTheOneQuestionOnceTheZoneIsFixed() {
        for (const bool useWindows : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 18000);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Zone);
            QVERIFY(!store.lastSeen());   // a reading writes no stamp here ...
            QVERIFY((useWindows ? ts.useWindowsTime() : ts.acknowledgeClock()).ok());
            QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 14, 0).ms);   // ... the confirmation does
            clock.setOsOffsetSeconds(10800);
            const TimeReading r = ts.read();
            QCOMPARE(r.utc.ms, clock.nowUtc().ms);   // right
            QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);   // and doubted
            QVERIFY(r.question == TimeQuestion::ZoneChanged);
            QVERIFY(ts.acknowledgeClock().ok());
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
        }
        // a Windows zone behind the mosque's leaves a stamp in the past: only the change is asked about, and it was silent before
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.acknowledgeClock().ok());
        clock.setOsOffsetSeconds(10800);
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
    }

    // Ruling 598, plain: the wall follows Windows, so it moves when the zones come to agree. Right if Windows' UTC was right, hours off if somebody had
    // set the clock by eye; the app cannot tell, so it asks once and shows the time before the change.
    void aPlainWallIsAskedAboutOnceWhenTheZonesComeToAgree() {
        for (const bool closed : {false, true}) {            // the app closed while the zone was changed
            for (const bool confirmedBefore : {false, true}) {
                for (const int answer : {0, 1, 2}) {         // «نعم», Windows' time, the phone
                    common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);   // the wall shows 12:00, its UTC is 9:00
                    MemoryTimeStore store;
                    {
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        if (confirmedBefore) QVERIFY(ts.acknowledgeClock().ok());
                        QCOMPARE(ts.read().wall.hour, 12);
                        QVERIFY(ts.read().question == TimeQuestion::None);
                        if (closed) store.reload();
                        else {
                            clock.setOsOffsetSeconds(10800);
                            const TimeReading r = ts.read();
                            QVERIFY(r.question == TimeQuestion::ZoneChanged);
                            QCOMPARE(r.wall.hour, 15);
                            QVERIFY(r.wallBeforeChange.has_value());
                            QCOMPARE(r.wallBeforeChange->hour, 12);
                        }
                    }
                    clock.setOsOffsetSeconds(10800);
                    for (int start = 0; start < 3; ++start) {   // it stays until somebody answers, and runs on
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        for (int i = 0; i < 2; ++i) {
                            const TimeReading r = ts.read();
                            QVERIFY(r.question == TimeQuestion::ZoneChanged);
                            QCOMPARE(r.wall.hour, 15 + start);
                            QVERIFY(!r.wallBeforeChange);   // ruling 676: nobody knows what happened to Windows' UTC while the app was closed
                            QVERIFY(!r.windowsWall);   // the taskbar shows what the wall shows
                        }
                        clock.advanceMs(common::kMsPerHour);
                        store.reload();
                    }
                    TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                    if (answer == 2) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), -3 * common::kMsPerHour)).id).ok());
                    else QVERIFY((answer == 0 ? ts.acknowledgeClock() : ts.useWindowsTime()).ok());
                    for (int start = 0; start < 2; ++start) {
                        TimeSource after(clock, zone("Asia/Baghdad"), kBuild, store);
                        const TimeReading r = after.read();
                        QVERIFY(r.question == TimeQuestion::None);
                        QVERIFY(!r.wallBeforeChange);
                        QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
                        QCOMPARE(r.wall.hour, answer == 2 ? 15 : 18);
                        store.reload();
                    }
                }
            }
        }
    }

    // Ruling 676: "before the change it was X" is said only while the app has seen Windows' UTC run on since the change. The wall shows 15:00, the zone is
    // put right (18:00), then the hour: 15:01 is right, and the line would say that the wall had shown 12:01. The question stays.
    void theTimeBeforeTheChangeIsNotNamedOnceWindowsClockWasSet() {
        const std::int64_t min = common::kMsPerMinute;
        struct Case { std::int64_t by; bool together; bool line; };
        for (const Case& c : {Case{0, false, true}, Case{2 * min - 1, false, true}, Case{-2 * min + 1, false, true}, Case{2 * min, false, false},
                              Case{-2 * min, false, false}, Case{-180 * min, false, false}, Case{-180 * min, true, false}}) {
            common::FakeClock clock(at(2027, 3, 1, 15, 0), 0);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QCOMPARE(ts.read().wall.hour, 15);
            clock.advanceMs(min);
            clock.setOsOffsetSeconds(10800);
            if (!c.together) QVERIFY(ts.read().wallBeforeChange.has_value());   // together: both are set between two readings
            clock.setUtc(common::plusMs(clock.nowUtc(), c.by));
            for (int i = 0; i < 3; ++i) {
                const TimeReading r = ts.read();
                QVERIFY(r.question == TimeQuestion::ZoneChanged);
                QCOMPARE(r.wallBeforeChange.has_value(), c.line);
                clock.advanceMs(60 * min);
            }
            if (c.line) continue;
            clock.setUtc(common::plusMs(clock.nowUtc(), -c.by));   // set back: what was seen is still not one piece
            QVERIFY(!ts.read().wallBeforeChange);
            clock.setOsOffsetSeconds(0);                           // a change of its own, seen whole
            ts.read();
            clock.setOsOffsetSeconds(10800);
            QVERIFY(ts.read().wallBeforeChange.has_value());
        }
    }

    // The same when the clock was set to a time before the build, where the zones are not compared, and has ticked past it since.
    void aClockSetBeforeTheBuildTakesTheLineAwayToo() {
        for (const bool zoneFirst : {true, false}) {
            common::FakeClock clock(at(2027, 3, 1, 15, 0), 0);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            ts.read();
            if (zoneFirst) {
                clock.setOsOffsetSeconds(10800);
                QVERIFY(ts.read().wallBeforeChange.has_value());
            }
            clock.setUtc(common::plusMs(kBuild, -4 * common::kMsPerHour));
            ts.read();
            clock.setOsOffsetSeconds(10800);
            ts.read();
            clock.advanceMs(5 * common::kMsPerHour);
            QVERIFY(ts.read().question != TimeQuestion::None);
            QVERIFY(!ts.read().wallBeforeChange);
        }
    }

    void theQuestionOfAChangedZoneOutlivesWhatHappensMeanwhile() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        clock.setOsOffsetSeconds(10800);
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
        store.failWrites = true;
        QVERIFY(!ts.acknowledgeClock().ok());
        QVERIFY(!ts.useWindowsTime().ok());
        store.failWrites = false;
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
        ts.setZone(zone("Asia/Riyadh"));          // the place is corrected, with the same offset
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
        QCOMPARE(ts.read().wallBeforeChange->hour, 12);
        clock.setOsOffsetSeconds(18000);          // a new disagreement: the question is the general one now
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        QVERIFY(!ts.read().wallBeforeChange);
        clock.setOsOffsetSeconds(10800);
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
        QCOMPARE(ts.read().wallBeforeChange->hour, 17);
        clock.setUtc(at(2010, 1, 1, 0, 0));       // the battery dies: that is said first, and the question waits
        QVERIFY(ts.read().question == TimeQuestion::BeforeBuild);
        clock.setUtc(at(2027, 3, 1, 12, 0));
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
        QVERIFY(ts.acknowledgeClock().ok());
        QVERIFY(ts.read().question == TimeQuestion::None);
    }

    // A phone's time, and then Windows' zone and clock in every order, with and without a restart. Nothing is asked while the app runs; the first start
    // after the zone was changed asks once, also when the zone seems not to have changed at all. A clock set while the app runs is absorbed (M-J plan
    // 2.4): the wall stays right; one set while it is closed is the named residue, off until the answer.
    void aPhoneTimeIsAskedAboutAtTheFirstStartAfterTheZoneChanged() {
        const std::int64_t h = common::kMsPerHour;
        const common::UtcMs right = at(2027, 3, 1, 12, 0);
        struct Act { int offset; std::int64_t utcBy; };
        struct Row { const char* name; int offset; std::int64_t windowsOff; std::vector<Act> running; std::optional<Act> closed; bool asked; std::int64_t wrongBy; };
        for (const Row& row : {
                 Row{"zone, from +0", 0, 0, {{10800, 0}}, std::nullopt, true, 0},
                 Row{"zone, from +5", 18000, 0, {{10800, 0}}, std::nullopt, true, 0},
                 Row{"zone, then UTC moved by the restart, from +0", 0, 0, {{10800, 0}}, Act{10800, -3 * h}, true, -3 * h},
                 Row{"zone, then UTC moved by the restart, from +5", 18000, 0, {{10800, 0}}, Act{10800, 2 * h}, true, 2 * h},
                 Row{"zone, power pulled: the old zone is back and UTC moved", 0, 0, {{10800, 0}}, Act{0, 3 * h}, true, 3 * h},
                 Row{"zone, power pulled, UTC right", 18000, 0, {{10800, 0}}, Act{18000, 0}, true, 0},
                 Row{"both wrong, both fixed", 0, -5 * h, {{10800, 5 * h}}, std::nullopt, true, 0},
                 Row{"the clock, then the zone, and left", 0, 0, {{0, 3 * h}, {10800, 0}}, std::nullopt, true, 0},
                 Row{"zone, while the app is closed", 0, 0, {}, Act{10800, 0}, true, 0},
                 Row{"both, while the app is closed", 0, -5 * h, {}, Act{10800, 5 * h}, true, 5 * h},
                 Row{"nothing", 0, 0, {}, Act{0, 0}, false, 0}}) {
            common::FakeClock clock(common::plusMs(right, row.windowsOff), row.offset);
            MemoryTimeStore store;
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY2(ts.confirmProposal(ts.proposeFromPhone(right).id).ok(), row.name);
                for (const Act& a : row.running) {
                    clock.setUtc(common::plusMs(clock.nowUtc(), a.utcBy));
                    clock.setOsOffsetSeconds(a.offset);
                    QVERIFY2(!store.correctionUnconfirmed(), row.name);
                    QVERIFY2(ts.read().question == TimeQuestion::None, row.name);
                }
            }
            store.reload();
            if (row.closed) {
                clock.setUtc(common::plusMs(clock.nowUtc(), row.closed->utcBy));
                clock.setOsOffsetSeconds(row.closed->offset);
            }
            for (int start = 0; start < 2; ++start) {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                const TimeReading r = ts.read();
                QVERIFY2((r.question == TimeQuestion::Confirm) == row.asked, row.name);
                QVERIFY2(common::diffMs(r.utc, right) == row.wrongBy, row.name);
                QVERIFY2(!r.wallBeforeChange, row.name);
                store.reload();
            }
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY2(ts.acknowledgeClock().ok(), row.name);
            store.reload();
            TimeSource last(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY2(last.read().question == TimeQuestion::None, row.name);   // once
        }
    }

    // The saved difference was right for the clock Windows had then. Whoever set that clock while the PC was off left no trace but the difference itself, so a
    // start of Windows asks; a start of the app alone does not. A new FakeClock is a PC that has just started, the same one an app that starts again.
    void aKeptDifferenceIsAskedAboutOnceAfterAStartOfWindows() {
        enum class Start { App, Windows, Fast };   // Fast: Windows' fast startup, where the time since boot goes on over the night
        const std::int64_t h = common::kMsPerHour, min = common::kMsPerMinute;
        struct Row { const char* name; std::int64_t ahead; Start start; std::int64_t off; std::int64_t setBy; bool asked; std::int64_t unstamped; };
        for (const Row& row : {
                 Row{"the clock put forward, PC off", 3 * h, Start::Windows, 8 * h, 3 * h, true, 0},
                 Row{"the clock put back, PC off", -3 * h, Start::Windows, 8 * h, -3 * h, true, 0},
                 Row{"nothing changed, the difference kept", 3 * h, Start::Windows, 8 * h, 0, true, 0},
                 Row{"nothing changed, a wall behind Windows", -3 * h, Start::Windows, 8 * h, 0, true, 0},
                 Row{"a quick restart of Windows", 3 * h, Start::Windows, min, 0, true, 0},
                 Row{"exactly 2 minutes", 2 * min, Start::Windows, 8 * h, 0, true, 0},
                 Row{"under 2 minutes", 2 * min - 1, Start::Windows, 8 * h, 0, false, 0},
                 Row{"a plain time", 0, Start::Windows, 8 * h, 0, false, 0},
                 Row{"the app alone", 3 * h, Start::App, min, 0, false, 0},
                 Row{"the app alone, Windows ahead", -3 * h, Start::App, min, 0, false, 0},
                 Row{"the app alone, after a crash with the oldest stamp", 3 * h, Start::App, min, 0, false, 70 * min},
                 Row{"the app alone, the clock put forward meanwhile", 3 * h, Start::App, min, 3 * h, true, 0},
                 Row{"the app alone, the clock put back by 5 minutes", 3 * h, Start::App, min, -5 * min, true, 0},
                 Row{"fast startup, the clock put forward", 3 * h, Start::Fast, 8 * h, 3 * h, true, 0},
                 Row{"fast startup, the clock put back", 3 * h, Start::Fast, 8 * h, -3 * h, true, 0},
                 Row{"fast startup, nothing changed", 3 * h, Start::Fast, 8 * h, 0, true, 0},
                 Row{"fast startup within the 90 minutes: cannot be told from the app alone", 3 * h, Start::Fast, 80 * min, 0, false, 0},
                 // The app closed for some minutes, Windows' clock set, the app opened: only the moment Windows started, by its own clock, tells it.
                 Row{"the app alone, Windows put right by an hour", h, Start::App, 5 * min, h, true, 0},
                 Row{"the app alone, the clock put forward by 5 minutes", 3 * h, Start::App, 5 * min, 5 * min, true, 0},
                 Row{"the app alone, the clock put back by as long as it was closed", 3 * h, Start::App, 5 * min, -5 * min, true, 0},
                 Row{"the app alone, the clock put back by an hour behind an old stamp", 3 * h, Start::App, 5 * min, -h, true, 70 * min},
                 Row{"the app alone, a wall behind Windows, the clock put forward", -3 * h, Start::App, 5 * min, 5 * min, true, 0},
                 Row{"the app alone, set forward by exactly 2 minutes", 3 * h, Start::App, 5 * min, 2 * min, true, 0},
                 Row{"the app alone, set back by exactly 2 minutes", 3 * h, Start::App, 5 * min, -2 * min, true, 0},
                 Row{"the app alone, set forward by less than 2 minutes", 3 * h, Start::App, 5 * min, 2 * min - 1, false, 0},
                 Row{"the app alone, set back by less than 2 minutes", 3 * h, Start::App, 5 * min, 1 - 2 * min, false, 0},
                 Row{"fast startup within the 90 minutes, the clock put forward", 3 * h, Start::Fast, 80 * min, 5 * min, true, 0},
                 Row{"a plain time, the clock set with the app closed", 0, Start::App, 5 * min, h, false, 0},
                 Row{"under 2 minutes from Windows, the clock set with the app closed", 2 * min - 1, Start::App, 5 * min, h, false, 0}}) {
            common::FakeClock first(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            {
                TimeSource ts(first, zone("Asia/Baghdad"), kBuild, store);
                (void)ts.read();
                if (row.ahead != 0) {
                    const std::uint64_t id = ts.beginWallEntry(ts.zone().wallAt(common::plusMs(first.nowUtc(), row.ahead))).entry.id;
                    if (row.ahead % min == 0) QVERIFY2(ts.setTimeAtWall(id).ok(), row.name);
                    else store.put(tied(row.ahead));
                }
                first.advanceMs(5 * h);
                (void)ts.read();
                first.advanceMs(row.unstamped);
            }
            common::FakeClock booted(common::plusMs(first.nowUtc(), row.off), 10800);
            if (row.start == Start::App) first.advanceMs(row.off);
            if (row.start == Start::Fast) first.sleepMs(row.off, false, true);
            common::FakeClock& clock = row.start == Start::Windows ? booted : first;
            clock.setUtc(common::plusMs(clock.nowUtc(), row.setBy));
            clock.advanceMs(min);
            for (int start = 0; start < 2; ++start) {   // until it is answered, by a start of the app alone too
                store.reload();
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                const TimeReading r = ts.read();
                QVERIFY2((r.question == TimeQuestion::Confirm) == row.asked, row.name);
                QVERIFY2(store.correctionUnconfirmed() == row.asked, row.name);   // saved
                QVERIFY2(!row.asked || r.windowsWall, row.name);                   // with both times
                QVERIFY2(countsDown(trustOf(r.warnings), r.tied) != row.asked, row.name);
                clock.advanceMs(min);
            }
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY2(ts.acknowledgeClock().ok(), row.name);
            }
            clock.advanceMs(min);
            store.reload();
            TimeSource again(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY2(again.read().question == TimeQuestion::None, row.name);   // once for this start of Windows
            common::FakeClock tomorrow(common::plusMs(clock.nowUtc(), 8 * h), 10800);
            store.reload();
            TimeSource next(tomorrow, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY2((next.read().question == TimeQuestion::Confirm) == (row.ahead >= 2 * min || row.ahead <= -2 * min), row.name);
        }
    }

    // Ordinary use asks nothing: Windows' clock runs away from the time since boot by some seconds a day, the PC sleeps, Windows is set while the app runs
    // (absorbed), and the app starts again every week, after a crash too. Only the last start, with Windows set while the app was closed, asks.
    void aStartOfTheAppAloneStaysSilentAfterDaysOfRunning() {
        const std::int64_t h = common::kMsPerHour, min = common::kMsPerMinute;
        for (const std::int64_t drift : {std::int64_t(500), std::int64_t(-500)}) {   // an hour: 84 seconds a week, 5 minutes and a half in all
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 3 * h)).id).ok());
            }
            for (int week = 0; week < 4; ++week) {
                store.reload();
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY2(ts.read().question == TimeQuestion::None, qPrintable(QString::number(week)));
                for (int hour = 0; hour < 7 * 24; ++hour) {
                    clock.advanceMs(h);
                    clock.setUtc(common::plusMs(clock.nowUtc(), drift));
                    QVERIFY(ts.read().question == TimeQuestion::None);
                }
                clock.setUtc(common::plusMs(clock.nowUtc(), week % 2 ? h : -h));   // set in front of the app
                QVERIFY(ts.read().question == TimeQuestion::None);
                QVERIFY(ts.lastJump()->outcome == ClockJump::Outcome::Absorbed);
                clock.sleepMs(20 * min, false, true);                               // closed or killed at once, and the PC sleeps
            }
            store.reload();
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY(ts.read().question == TimeQuestion::None);
            }
            clock.advanceMs(5 * min);
            clock.setUtc(common::plusMs(clock.nowUtc(), 5 * min));
            store.reload();
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.read().question == TimeQuestion::Confirm);
        }
    }

    // What the comparison does not decide: a clock that is not real time, and a file of an older version (no such value): as before it.
    void aClockSetWithTheAppClosedIsNotSeenWithoutAValueOrARealClock() {
        for (const bool realClock : {true, false}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            clock.setJudgesJumps(realClock);
            MemoryTimeStore store;
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 15, 0)).id).ok());
            }
            clock.advanceMs(5 * common::kMsPerHour);   // running since long before the stamp
            QVERIFY(store.setLastSeen(common::plusMs(clock.nowUtc(), 3 * common::kMsPerHour)).ok());
            if (realClock) store.put(tied(3 * common::kMsPerHour));
            for (int start = 0; start < 2; ++start) {   // the second one after an update has the value of the first
                clock.advanceMs(5 * common::kMsPerMinute);
                clock.setUtc(common::plusMs(clock.nowUtc(), 5 * common::kMsPerMinute));
                store.reload();
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QCOMPARE(ts.read().question == TimeQuestion::Confirm, realClock && start == 1);
            }
        }
    }

    // Windows set before the build while the app was closed, then put right in front of it: what counts is where the clock is after the repair.
    void aClockSetBeforeTheBuildAndBackIsJudgedOnceItIsRepaired() {
        for (const std::int64_t left : {std::int64_t(0), 5 * common::kMsPerMinute}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 15, 0)).id).ok());
                clock.advanceMs(5 * common::kMsPerHour);
                (void)ts.read();
            }
            clock.setUtc(at(2010, 1, 1, 0, 0));
            store.reload();
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.read().question == TimeQuestion::BeforeBuild);
            clock.advanceMs(common::kMsPerMinute);
            clock.setUtc(common::plusMs(at(2027, 3, 1, 17, 1), left));
            QCOMPARE(ts.read().question == TimeQuestion::Confirm, left != 0);
        }
    }

    // The price, in a PC whose time since boot does not count a sleep: Microsoft says it does. The sleep with the app closed is then taken for a set clock.
    void aSleepTheTimeSinceBootDoesNotCountIsAskedAbout() {
        for (const bool counts : {true, false}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            {
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 15, 0)).id).ok());
                clock.advanceMs(common::kMsPerDay);
                (void)ts.read();
            }
            clock.sleepMs(20 * common::kMsPerMinute, counts, counts);
            store.reload();
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QCOMPARE(ts.read().question == TimeQuestion::Confirm, !counts);
        }
    }

    // The stamp must not stop under a zone warning: every weekly restart would look like a PC that was off for days.
    void aKeptDifferenceUnderAZoneWarningIsNotAskedAboutByTheAppAlone() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(clock.nowUtc()).id).ok());
        for (int day = 0; day < 7; ++day) {
            clock.advanceMs(common::kMsPerDay);
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Zone);
        }
        clock.advanceMs(common::kMsPerMinute);
        store.reload();
        TimeSource app(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(app.read().question == TimeQuestion::None);
        store.reload();
        common::FakeClock booted(common::plusMs(clock.nowUtc(), common::kMsPerHour), 0);
        TimeSource next(booted, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(next.read().question == TimeQuestion::Confirm);
    }

    // time.json was locked at the start and is read hours later: judged by what it was at the start of the app. (Until then the store is in Doubt.)
    void aKeptDifferenceReadLateIsJudgedAsAtTheStart() {
        for (const bool windowsStarted : {true, false}) {
            const common::UtcMs quit = at(2027, 3, 1, 12, 0);
            common::FakeClock clock(common::plusMs(quit, -5 * common::kMsPerHour), 10800);
            if (windowsStarted) clock.setUtc(common::plusMs(quit, common::kMsPerMinute));
            else clock.advanceMs(5 * common::kMsPerHour + common::kMsPerMinute);
            MemoryTimeStore store;
            SavedTime notRead;
            notRead.unconfirmed = true;
            store.put(notRead);
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            (void)ts.read();
            clock.advanceMs(3 * common::kMsPerHour);
            (void)ts.read();
            QVERIFY(!store.lastSeen());
            QVERIFY(store.setLastSeen(common::plusMs(quit, common::kMsPerHour)).ok());
            store.put(afterReload(tied(common::kMsPerHour)));
            QCOMPARE(ts.read().question == TimeQuestion::Confirm, windowsStarted);
        }
    }

    // A dead battery on top: the date before the build is said first, and the repaired clock is asked about when it comes.
    void aKeptDifferenceIsAskedAboutOnceTheDateIsRepaired() {
        MemoryTimeStore store;
        {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 15, 0)).id).ok());
        }
        store.reload();
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.read().question == TimeQuestion::BeforeBuild);
        clock.setUtc(at(2027, 3, 2, 12, 0));
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
    }

    // Ruling 657: a confirmation in the run in which Windows' zone changed says nothing about what the restart does to its clock. The first start after it
    // asks all the same, once; the answer given at a later start of the app ends it.
    void theMarkOutlivesAConfirmationInTheSameRun() {
        const std::int64_t h = common::kMsPerHour;
        for (const int by : {0, 1, 2, 3}) {                               // «نعم», another phone time, Windows' time, «نعم» twice
            for (const std::int64_t restartMoves : {std::int64_t(0), -3 * h}) {   // Windows' UTC across the restart
                for (const int answer : {0, 1, 2}) {                      // at the next start: «نعم», Windows' time, the phone
                    common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
                    MemoryTimeStore store;
                    std::int64_t k = h;
                    {
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), k)).id).ok());
                        clock.setOsOffsetSeconds(10800);
                        QVERIFY(ts.read().question == TimeQuestion::None);
                        if (by == 1) k = 2 * h;
                        if (by == 2) k = 0;
                        if (by == 1) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), k)).id).ok());
                        else QVERIFY((by == 2 ? ts.useWindowsTime() : ts.acknowledgeClock()).ok());
                        if (by == 3) QVERIFY(ts.acknowledgeClock().ok());
                        const TimeReading r = ts.read();
                        QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);   // in this run it is confirmed
                        QVERIFY(r.question == TimeQuestion::None);
                        QVERIFY(!r.lostAtRestart);                            // and nothing will be lost: an update may go on
                        QCOMPARE(r.utc.ms, clock.nowUtc().ms + k);
                    }
                    store.reload();
                    clock.setUtc(common::plusMs(clock.nowUtc(), restartMoves));
                    for (int start = 0; start < 2; ++start) {   // and at every start until somebody answers
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        const TimeReading r = ts.read();
                        QVERIFY(r.question == TimeQuestion::Confirm);
                        QCOMPARE(r.utc.ms, clock.nowUtc().ms + k);
                        QCOMPARE(r.windowsWall.has_value(), k != 0);          // both times when they differ
                        QVERIFY(!r.lostAtRestart);
                        store.reload();
                    }
                    {
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        ts.read();
                        if (answer == 2) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 5 * h)).id).ok());
                        else QVERIFY((answer == 0 ? ts.acknowledgeClock() : ts.useWindowsTime()).ok());
                        QVERIFY(!store.saved().askNextStart);
                    }
                    for (int start = 0; start < 3; ++start) {   // answered: never again
                        store.reload();
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        QVERIFY(ts.read().question == TimeQuestion::None);
                    }
                    if (answer == 1) continue;   // plain now: a change of zone is its own question
                    TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                    ts.read();
                    clock.setOsOffsetSeconds(18000);   // a second change
                    QVERIFY(ts.read().question == TimeQuestion::None);
                    QCOMPARE(store.saved().askNextStart, store.saved().tiedMs.has_value());   // a plain wall: with the confirmation
                    QVERIFY(ts.acknowledgeClock().ok());
                    QVERIFY(store.saved().askNextStart);
                    store.reload();
                    QVERIFY(store.correctionUnconfirmed());
                }
            }
        }
    }

    // Ruling 675: within a run, once Windows' offset has changed against the mosque's rules, every confirmation after it carries the mark, plain ones
    // included, whatever was in force at the change. One row for each way to get there. The run itself asks what it always asked; the starts after it ask
    // once, and an answer there ends it.
    void everyConfirmationAfterAChangeOfTheZoneIsAskedAboutOnceAtALaterStart() {
        const std::int64_t h = common::kMsPerHour;
        const common::UtcMs now = at(2027, 3, 1, 12, 0), bios = at(2010, 1, 1, 0, 0);
        enum class How { Plain, PlainNotRead, PlainBroken, MarkedThenPerRun, PerRun, PerRunNotRead, ClockSetTwice, BeforeTheBuild, OldForm, TiedWhileDead };
        enum class By { Yes, AgreeingPhone, OtherPhone, WindowsTime };
        for (const How how : {How::Plain, How::PlainNotRead, How::PlainBroken, How::MarkedThenPerRun, How::PerRun, How::PerRunNotRead, How::ClockSetTwice,
                              How::BeforeTheBuild, How::OldForm, How::TiedWhileDead}) {
            for (const By by : {By::Yes, By::AgreeingPhone, By::OtherPhone, By::WindowsTime}) {
                for (const bool changes : {true, false}) {
                    const QByteArray where = "how " + QByteArray::number(int(how)) + " by " + QByteArray::number(int(by)) + (changes ? " changed" : " unchanged");
                    const int from = how == How::PlainBroken || !changes ? 10800 : 0, to = how == How::PlainBroken && changes ? 0 : 10800;
                    common::FakeClock clock(how == How::BeforeTheBuild ? bios : now, from);
                    MemoryTimeStore store;
                    if (how == How::OldForm) {
                        SavedTime old;
                        old.correctionMs = h;
                        store.put(old);
                        store.reload();
                    }
                    {
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        const auto phone = [&](common::UtcMs t) { return ts.confirmProposal(ts.proposeFromPhone(t).id).ok(); };
                        ts.read();
                        switch (how) {
                            case How::Plain:
                            case How::PlainBroken:
                            case How::OldForm: clock.setOsOffsetSeconds(to); ts.read(); break;
                            case How::PlainNotRead: clock.setOsOffsetSeconds(to); break;   // the confirmation is the first reading after the change
                            case How::MarkedThenPerRun:
                            case How::PerRun:
                            case How::PerRunNotRead:
                                if (how == How::MarkedThenPerRun) {
                                    QVERIFY(phone(common::plusMs(now, h)));
                                    clock.setOsOffsetSeconds(to);
                                    ts.read();
                                    QCOMPARE(store.saved().askNextStart, changes);
                                }
                                clock.setUtc(common::plusMs(kBuild, -6 * h));
                                QVERIFY(phone(now));
                                QVERIFY(store.onlyThisRun());
                                if (how == How::PerRun) clock.setOsOffsetSeconds(to);
                                ts.read();
                                QVERIFY(store.onlyThisRun() && !store.saved().askNextStart);   // ruling 633
                                if (how == How::PerRunNotRead) clock.setOsOffsetSeconds(to);
                                clock.advanceMs(12 * h);                                       // ticks past the build
                                if (how != How::PerRunNotRead) ts.read();
                                break;
                            case How::ClockSetTwice:   // zone and clock in one go to a date long ago, and the clock back
                                clock.setUtc(bios);
                                clock.setOsOffsetSeconds(to);
                                ts.read();
                                clock.setUtc(now);
                                ts.read();
                                break;
                            case How::BeforeTheBuild:  // the battery is dead from the first reading on: the zone is put right first, then the clock
                            case How::TiedWhileDead:
                                if (how == How::TiedWhileDead) QVERIFY(phone(common::plusMs(now, 2 * h)));
                                clock.setUtc(bios);
                                ts.read();
                                clock.setOsOffsetSeconds(to);
                                ts.read();
                                clock.setUtc(now);
                                ts.read();
                                break;
                        }
                        switch (by) {
                            case By::Yes: QVERIFY2(ts.acknowledgeClock().ok(), where.constData()); break;
                            case By::AgreeingPhone: {
                                const TimeProposal p = ts.proposeFromPhone(common::plusMs(ts.read().utc, common::kMsPerMinute));
                                // a phone that agrees with a time nobody doubts has nothing to confirm: the operator says «نعم» then
                                const bool ignored = p.outcome == ProposalOutcome::IgnoredSmall;
                                QVERIFY2(ignored || p.ackOnly, where.constData());
                                QVERIFY2((ignored ? ts.acknowledgeClock() : ts.confirmProposal(p.id)).ok(), where.constData());
                                break;
                            }
                            case By::OtherPhone: QVERIFY2(phone(common::plusMs(ts.read().utc, h)), where.constData()); break;
                            case By::WindowsTime: QVERIFY2(ts.useWindowsTime().ok(), where.constData()); break;
                        }
                        const TimeReading r = ts.read();
                        QVERIFY2(r.question == TimeQuestion::None, where.constData());   // in this run it is confirmed
                        QVERIFY2(!store.onlyThisRun() && !r.lostAtRestart, where.constData());
                        QVERIFY2(store.saved().askNextStart == changes, where.constData());
                    }
                    for (int start = 0; start < 5; ++start) {
                        store.reload();
                        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                        const TimeReading r = ts.read();
                        const bool dayOff = store.saved().tiedMs.value_or(0) >= kDoubtCorrectionMs;   // ruling 378 asks about that at every start
                        QVERIFY2(dayOff || r.question == (changes && start < 2 ? TimeQuestion::Confirm : TimeQuestion::None), where.constData());
                        QVERIFY2(!r.wallBeforeChange, where.constData());
                        if (start == 1 && r.question != TimeQuestion::None) QVERIFY(ts.acknowledgeClock().ok());   // answered: never again
                    }
                }
            }
        }
    }

    void aTimeThatStaysPerRunCarriesNoMarkAfterAZoneChange() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 0);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        clock.setOsOffsetSeconds(10800);
        ts.read();
        for (int i = 0; i < 2; ++i) {
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12 + i, 0)).id).ok());
            ts.read();
            QVERIFY(store.onlyThisRun());
            QVERIFY(!store.saved().askNextStart);
        }
    }

    // Windows and the mosque switch together, each by its own clock: nobody changed a zone, whatever was confirmed before or after the switch, over a
    // plain wall or under a phone's time. Nor is the mosque's place, when it is corrected, or a clock set over years, where the date brings another
    // offset with it.
    void whatIsNoChangeOfTheZoneIsNeverAskedAbout() {
        const Zone london = zone("Europe/London");
        for (const std::int64_t k : {std::int64_t(0), 5 * common::kMsPerMinute, -5 * common::kMsPerMinute, 3 * common::kMsPerHour, -3 * common::kMsPerHour}) {
            for (const bool spring : {true, false}) {
                for (const bool before : {true, false}) {
                    const common::UtcMs change = spring ? at(2027, 3, 28, 1, 0) : at(2027, 10, 31, 1, 0);
                    common::FakeClock clock(common::plusMs(change, -6 * common::kMsPerHour), london.offsetSecondsAt(common::plusMs(change, -1)));
                    MemoryTimeStore store;
                    TimeSource ts(clock, london, kBuild, store);
                    const auto confirm = [&] {
                        return k == 0 ? ts.acknowledgeClock().ok() : ts.confirmProposal(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), k)).id).ok();
                    };
                    if (before) QVERIFY(confirm());
                    for (int i = 0; i < 12 * 12; ++i) {
                        ts.read();
                        clock.advanceMs(5 * common::kMsPerMinute);
                        clock.setOsOffsetSeconds(london.offsetSecondsAt(clock.nowUtc()));
                    }
                    QVERIFY(before ? ts.acknowledgeClock().ok() : confirm());
                    QVERIFY(ts.read().question == TimeQuestion::None);
                    QVERIFY(!store.saved().askNextStart);
                    store.reload();
                    TimeSource next(clock, london, kBuild, store);
                    QVERIFY(next.read().question == TimeQuestion::None);
                }
            }
        }
        for (const bool place : {true, false}) {
            common::FakeClock clock(place ? at(2027, 3, 1, 12, 0) : at(2010, 7, 1, 0, 0), place ? 10800 : 14400);   // 2010: an old rule of Windows
            MemoryTimeStore store;
            TimeSource ts(clock, zone(place ? "Europe/London" : "Asia/Baghdad"), kBuild, store);
            ts.read();
            if (place) ts.setZone(zone("Asia/Baghdad"));
            clock.setUtc(at(2027, 3, 1, 12, 0));
            clock.setOsOffsetSeconds(10800);
            ts.read();
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 13, 0)).id).ok());
            QVERIFY(!store.saved().askNextStart);
        }
    }

    // Answered at a start, and Windows' zone changed again in that same run before the answer: that change has a restart of its own ahead.
    void aChangeInTheRunOfTheAnswerIsMarkedForItself() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
        MemoryTimeStore store;
        SavedTime s = tied(common::kMsPerHour);
        s.zoneDiffMs = -3 * common::kMsPerHour;
        s.correctionMs = 4 * common::kMsPerHour;
        s.askNextStart = true;
        store.put(s);
        store.reload();
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        clock.setOsOffsetSeconds(10800);
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        QVERIFY(ts.acknowledgeClock().ok());
        QVERIFY(ts.read().question == TimeQuestion::None);
        store.reload();
        QVERIFY(store.correctionUnconfirmed());
    }

    // Ruling 633: a time of this run only carries no mark, also when a marked time was there before it.
    void aTimeOfThisRunOnlyCarriesNoMark() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(clock.nowUtc()).id).ok());
        clock.setOsOffsetSeconds(10800);
        ts.read();
        QVERIFY(store.saved().askNextStart);
        clock.setUtc(at(2010, 1, 1, 0, 0));   // absorbed (M-J plan 2.4): the phone's time stays, for this run only, and without the mark
        QCOMPARE(ts.read().utc.ms, at(2027, 3, 1, 12, 0).ms);
        QVERIFY(store.onlyThisRun());
        QVERIFY(!store.saved().askNextStart);
        QVERIFY(store.saved().perRun);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 30)).id).ok());
        QVERIFY(store.onlyThisRun());
        QVERIFY(!store.saved().askNextStart);
    }

    // A mosque in London, in autumn. Windows follows: the switch is never a question (a phone's time 5 h from Windows' is asked about after
    // the two days off, switch or not). Windows never switches: a phone's time stays right and is asked about only when the switch found the app closed; a plain wall whose clock was set by hand in summer moves, and is asked about.
    void theSwitchOfSummerTimeAsksOnlyWhereWindowsDoesNotFollow() {
        const common::UtcMs summer = at(2027, 10, 30, 12, 0), winter = at(2027, 11, 1, 12, 0);
        struct Row { const char* name; int offset, offsetAfter; std::int64_t windowsOff; bool phone; TimeQuestion running, closed; std::int64_t wrongBy; };
        const std::int64_t h = common::kMsPerHour;
        const TimeQuestion none = TimeQuestion::None;
        for (const Row& row : {Row{"follows, plain", 3600, 0, 0, false, none, none, 0}, Row{"follows, phone", 3600, 0, -5 * h, true, none, TimeQuestion::Confirm, 0},
                               Row{"stays on summer time, phone", 3600, 3600, -5 * h, true, none, TimeQuestion::Confirm, 0},
                               Row{"never on summer time, phone", 0, 0, 0, true, none, TimeQuestion::Confirm, 0},
                               Row{"never on summer time, clock set by hand", 0, 0, h, false, TimeQuestion::ZoneChanged, TimeQuestion::ZoneChanged, h}}) {
            for (const bool off : {false, true}) {
                common::FakeClock clock(common::plusMs(summer, row.windowsOff), row.offset);
                MemoryTimeStore store;
                {
                    TimeSource ts(clock, zone("Europe/London"), kBuild, store);
                    QVERIFY2((row.phone ? ts.confirmProposal(ts.proposeFromPhone(summer).id) : ts.acknowledgeClock()).ok(), row.name);
                    QVERIFY2(ts.read().utc == summer, row.name);
                    if (!off) {
                        for (common::UtcMs t = summer; t < winter; t = common::plusMs(t, 10 * common::kMsPerMinute)) {
                            clock.advanceMs(10 * common::kMsPerMinute);
                            clock.setOsOffsetSeconds(clock.nowUtc() < at(2027, 10, 31, 1, 0) ? row.offset : row.offsetAfter);
                            ts.read();
                        }
                        QVERIFY2(ts.read().question == row.running, row.name);
                    }
                }
                store.reload();
                if (off) clock.advanceMs(common::diffMs(winter, summer));
                clock.setOsOffsetSeconds(row.offsetAfter);
                TimeSource ts(clock, zone("Europe/London"), kBuild, store);
                const TimeReading r = ts.read();
                QVERIFY2(r.question == (off ? row.closed : row.running), row.name);
                QVERIFY2(common::diffMs(r.utc, winter) == row.wrongBy, row.name);
            }
        }
    }

    // Both zones right, a phone's time in force, and Windows' clock off by `k`: Windows and the mosque pass the switch `k` apart by the true time, which is
    // nobody changing a zone. Not asked in the run, at a start after it, or at a start between the two switches.
    void aClockThatIsOffPassesTheSwitchWithoutAQuestion() {
        for (const std::int64_t k : {3 * common::kMsPerMinute, -3 * common::kMsPerMinute, 5 * common::kMsPerHour, -5 * common::kMsPerHour}) {
            for (const bool spring : {true, false}) {
                const Zone london = zone("Europe/London");
                const common::UtcMs change = spring ? at(2027, 3, 28, 1, 0) : at(2027, 10, 31, 1, 0);
                for (const int restartAt : {-1, 239, 241, 240, 479}) {   // minutes from 4 hours before Windows' switch (it is at 240); -1: never
                    common::FakeClock clock(common::plusMs(change, -4 * common::kMsPerHour), london.offsetSecondsAt(common::plusMs(change, -1)));
                    MemoryTimeStore store;
                    auto ts = std::make_unique<TimeSource>(clock, london, kBuild, store);
                    QVERIFY(ts->confirmProposal(ts->proposeFromPhone(common::plusMs(clock.nowUtc(), k)).id).ok());
                    for (int minute = 0; minute <= 10 * 60; ++minute) {
                        clock.setOsOffsetSeconds(london.offsetSecondsAt(clock.nowUtc()));
                        if (minute == restartAt) {
                            store.reload();
                            ts = std::make_unique<TimeSource>(clock, london, kBuild, store);
                        }
                        const TimeReading r = ts->read();
                        QCOMPARE(common::diffMs(r.utc, clock.nowUtc()), k);
                        QVERIFY(r.question == TimeQuestion::None);
                        QVERIFY(!store.saved().askNextStart);
                        QCOMPARE(store.saved().zoneDiffMs.value_or(-1), std::int64_t(0));
                        clock.advanceMs(common::kMsPerMinute);
                    }
                }
            }
        }
    }

    // A day or more (ruling 378) and a changed zone at the same start: one question, one answer.
    void twoReasonsToAskAreOneQuestion() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);
        MemoryTimeStore store;
        {
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 5, 12, 0)).id).ok());
        }
        store.reload();
        clock.setOsOffsetSeconds(10800);
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        QVERIFY(ts.read().windowsWall.has_value());
        QVERIFY(ts.acknowledgeClock().ok());
        QVERIFY(ts.read().question == TimeQuestion::None);
        QCOMPARE(ts.read().utc.ms, at(2027, 3, 5, 12, 0).ms);
    }

    // Ruling 597: a phone's time is tied to Windows' UTC, so whoever fixes the zone afterwards does not move the wall. (It was OPEN: 2 hours behind from
    // +5, 3 hours ahead and silent from +0.) The next start asks once, because nobody knows what the restart did to Windows' UTC.
    void aPhoneTimeConfirmedUnderAZoneWarningStaysRightOnceTheZoneIsFixed() {
        for (const int offset : {18000, 0}) {
            for (const std::int64_t windowsOff : {std::int64_t(0), -5 * common::kMsPerHour}) {
                const common::UtcMs right = at(2027, 3, 1, 12, 0);
                common::FakeClock clock(common::plusMs(right, windowsOff), offset);
                MemoryTimeStore store;
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                const TimeProposal p = ts.proposeFromPhone(right);
                QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
                QVERIFY(ts.confirmProposal(p.id).ok());
                QCOMPARE(ts.read().utc.ms, right.ms);
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Zone);
                clock.setOsOffsetSeconds(10800);
                for (int i = 0; i < 3; ++i) {
                    const TimeReading r = ts.read();
                    QCOMPARE(r.utc.ms, right.ms);
                    QVERIFY(r.question == TimeQuestion::None);
                    QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
                }
                store.reload();
                TimeSource next(clock, zone("Asia/Baghdad"), kBuild, store);
                QCOMPARE(next.read().utc.ms, right.ms);
                QVERIFY(next.read().question == TimeQuestion::Confirm);
                QVERIFY(next.acknowledgeClock().ok());
                QVERIFY(next.read().question == TimeQuestion::None);
                store.reload();
                TimeSource last(clock, zone("Asia/Baghdad"), kBuild, store);
                QCOMPARE(last.read().utc.ms, right.ms);
                QVERIFY(last.read().question == TimeQuestion::None);   // once
            }
        }
    }

    void aTimeTiedWithZeroIsNotPlain() {
        for (const bool byPhone : {true, false}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);   // Windows' UTC is right, its zone is 3 hours behind
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY((byPhone ? ts.confirmProposal(ts.proposeFromPhone(clock.nowUtc()).id) : ts.acknowledgeClock()).ok());
            QCOMPARE(store.saved().tiedMs.value_or(-1), std::int64_t(byPhone ? 0 : -1));
            store.reload();
            QCOMPARE(store.saved().tiedMs.value_or(-1), std::int64_t(byPhone ? 0 : -1));
            QCOMPARE(ts.read().utc.ms, (byPhone ? at(2027, 3, 1, 12, 0) : at(2027, 3, 1, 9, 0)).ms);
            // «نعم» and the phone that agrees keep the form they find
            QVERIFY(ts.acknowledgeClock().ok());
            QCOMPARE(store.saved().tiedMs.has_value(), byPhone);
            QVERIFY(ts.useWindowsTime().ok());
            QVERIFY(!store.saved().tiedMs);
            QCOMPARE(ts.read().utc.ms, at(2027, 3, 1, 9, 0).ms);
        }
    }

    // Ruling 598: correcting the mosque's place never asks, now or at the next start, and a phone's time stays right.
    void correctingTheMosquesPlaceNeverAsks() {
        const common::UtcMs right = at(2027, 3, 1, 12, 0);
        for (const char* from : {"Asia/Dubai", "Europe/London"}) {
            for (const int how : {0, 1, 2}) {                        // a phone's time, «نعم», nothing (the first-run screen)
                for (const std::int64_t windowsOff : {std::int64_t(0), -5 * common::kMsPerHour}) {
                    if (how != 0 && windowsOff != 0) continue;
                    common::FakeClock clock(common::plusMs(right, windowsOff), 10800);
                    MemoryTimeStore store;
                    TimeSource ts(clock, zone(from), kBuild, store);
                    if (how == 0) QVERIFY(ts.confirmProposal(ts.proposeFromPhone(right).id).ok());
                    if (how == 1) QVERIFY(ts.acknowledgeClock().ok());
                    ts.read();
                    const common::CivilDateTime wall = ts.read().wall;
                    ts.setZone(zone("Asia/Riyadh"));
                    QCOMPARE(store.saved().zoneDiffMs.value_or(-1), std::int64_t(0));
                    QCOMPARE(ts.read().utc.ms, right.ms);
                    if (how != 0) QVERIFY(ts.read().wall == wall);   // it follows Windows' wall fields
                    QVERIFY(!store.correctionUnconfirmed());
                    QVERIFY(!store.saved().askNextStart);
                    store.reload();
                    TimeSource next(clock, zone("Asia/Riyadh"), kBuild, store);
                    QCOMPARE(next.read().utc.ms, right.ms);
                    QVERIFY(!store.correctionUnconfirmed());
                }
            }
        }
    }

    void whatWindowsDidJustBeforeThePlaceWasCorrectedIsStillMarked() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 18000);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Dubai"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(clock.nowUtc()).id).ok());
        clock.setOsOffsetSeconds(10800);   // no reading in between
        ts.setZone(zone("Asia/Riyadh"));
        QCOMPARE(ts.read().utc.ms, clock.nowUtc().ms);
        QVERIFY(store.saved().askNextStart);
    }

    // Summer time while the app runs; Windows switches by its own clock, 3 hours behind here. Windows and the mosque together: nothing has changed between them. The mosque alone: not Windows' doing. Windows
    // alone (its rules are old): its offset has changed, the next start asks.
    void summerTimeUnderATiedTimeIsMarkedOnlyWhenWindowsMovesAlone() {
        struct Case { const char* name; common::UtcMs before; int offset; int offsetAfter; bool marked; };
        for (const Case& c : {Case{"Europe/London", at(2027, 10, 31, 0, 30), 3600, 0, false}, Case{"Europe/London", at(2027, 10, 31, 0, 30), 3600, 3600, false},
                              Case{"Europe/London", at(2027, 3, 28, 0, 30), 0, 3600, false}, Case{"Asia/Baghdad", at(2027, 3, 28, 0, 30), 10800, 14400, true},
                              Case{"Europe/London", at(2027, 10, 31, 0, 30), 7200, 3600, false}}) {   // Windows one zone further east, switching with it
            const std::int64_t behind = 3 * common::kMsPerHour;
            common::FakeClock clock(common::plusMs(c.before, -behind), c.offset);
            MemoryTimeStore store;
            TimeSource ts(clock, zone(c.name), kBuild, store);
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(c.before).id).ok());
            for (int minute = 0; minute <= 240; minute += 10) {
                clock.setOsOffsetSeconds(clock.nowUtc() < common::plusMs(c.before, 30 * common::kMsPerMinute) ? c.offset : c.offsetAfter);
                QCOMPARE(ts.read().utc.ms, c.before.ms + minute * common::kMsPerMinute);
                QVERIFY(!store.correctionUnconfirmed());
                clock.advanceMs(10 * common::kMsPerMinute);
            }
            QCOMPARE(store.saved().askNextStart, c.marked);
            store.reload();
            QCOMPARE(store.correctionUnconfirmed(), c.marked);
        }
    }

    // Before the build the zones are not compared: Windows in 2010 may use other summer-time rules than today's.
    void aDeadBatterySaysNothingAboutTheZones() {
        for (const bool phone : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            QVERIFY((phone ? ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 13, 0)).id) : ts.acknowledgeClock()).ok());
            const std::int64_t diff = store.saved().zoneDiffMs.value_or(-1);
            QCOMPARE(diff, std::int64_t(0));
            clock.setUtc(at(2010, 7, 1, 0, 0));
            clock.setOsOffsetSeconds(14400);
            // the set clock itself (M-J plan 2.4): a plain wall shows the date for what it is (Unset); a phone's time is kept for this run, and under
            // it Windows' +4 against Baghdad's +3 is the zone's warning, as in theZonesNeverMoveATimeOfThisRunOnly (rulings 597, 633; f4c913d1). What
            // "says nothing about the zones" means here: no zone is tracked, no mark, no zone question (below).
            const TimeReading dead = ts.read();
            QVERIFY2(trustOf(dead.warnings) == (phone ? TimeTrust::Zone : TimeTrust::Unset),
                     qPrintable(QStringLiteral("phone=%1 trust=%2 (0 Trusted, 1 Zone, 2 Doubt, 3 Unset) warnings=%3")
                                    .arg(phone).arg(int(trustOf(dead.warnings))).arg(dead.warnings)));
            QCOMPARE(dead.lostAtRestart, phone);
            QCOMPARE(store.saved().zoneDiffMs.value_or(-1), std::int64_t(0));
            clock.setUtc(at(2027, 3, 1, 12, 5));
            clock.setOsOffsetSeconds(10800);
            // repaired: the one question is the set clock's, never one about the zones, and no mark for the next start
            QVERIFY(ts.read().question == TimeQuestion::Confirm);
            QCOMPARE(ts.read().utc.ms, at(2027, 3, 1, 12, 5).ms);
            QVERIFY(!store.saved().askNextStart);
            QVERIFY(store.correctionUnconfirmed());
            QVERIFY(ts.acknowledgeClock().ok());
            QVERIFY(ts.read().question == TimeQuestion::None);
            QVERIFY(!store.saved().askNextStart);
        }
    }

    // Ruling 633: no zone is tracked and no mark is left under a time of this run only, also when Windows has ticked past the build. It is dropped and
    // asked about by the next start anyway.
    void theZonesAreNotTrackedUnderATimeOfThisRunOnly() {
        for (const bool pastTheBuild : {true, false}) {
            for (const int offset : {14400, 0}) {   // one hour more, three hours less
                common::FakeClock clock(pastTheBuild ? common::plusMs(kBuild, -common::kMsPerHour) : at(2010, 1, 1, 0, 0), 10800);
                MemoryTimeStore store;
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
                clock.advanceMs(2 * common::kMsPerHour);
                ts.read();
                const int writes = store.writes;
                const auto untouched = [&] {
                    return ts.read().utc == at(2027, 3, 1, 14, 0) && ts.read().lostAtRestart && store.onlyThisRun() && store.writes == writes &&
                           !store.correctionUnconfirmed() && !store.saved().askNextStart && store.saved().zoneDiffMs.value_or(-1) == 0;
                };
                QVERIFY(untouched());
                clock.setOsOffsetSeconds(offset);   // Windows' zone is not its clock: nothing ends (ruling 613 compares UTC)
                QVERIFY(untouched());
                ts.setZone(zone("Asia/Dubai"));
                QVERIFY(untouched());
                store.reload();
                QVERIFY(store.correctionUnconfirmed());
            }
        }
    }

    // ... and when Windows has ticked past the build, the next confirmation is one for good. It starts from the offset of that reading, and it carries
    // the mark when Windows' offset changed in this run, before or after it (ruling 675).
    void trackingStartsAtTheConfirmationThatMakesATimeLasting() {
        struct Case { int before, after; bool marked; };
        for (const Case& c : {Case{10800, 10800, false}, Case{18000, 18000, true}, Case{10800, 18000, true}, Case{18000, 10800, true}}) {
            common::FakeClock clock(at(2027, 2, 1, 0, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            ts.read();
            clock.setUtc(common::plusMs(kBuild, -common::kMsPerHour));
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
            clock.advanceMs(2 * common::kMsPerHour);
            ts.read();                              // past the build, on +3
            clock.setOsOffsetSeconds(c.before);     // still for this run only; no reading before the phone's
            QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 15, 0)).id).ok());
            QVERIFY(!store.onlyThisRun());
            QCOMPARE(store.saved().zoneDiffMs.value_or(-1), std::int64_t(c.before - 10800) * 1000);
            clock.setOsOffsetSeconds(c.after);      // at the very next reading
            QCOMPARE(ts.read().utc.ms, at(2027, 3, 1, 15, 0).ms);
            QCOMPARE(store.saved().askNextStart, c.marked);
        }
    }

    // Ruling 633: whatever happens to the zones under a time of this run only, the instant shown stays right. Only a clock that is set ends it.
    void theZonesNeverMoveATimeOfThisRunOnly() {
        struct Step { int offset; const char* mosque; std::int64_t setBy; std::int64_t pass; TimeTrust trust; bool ends; };
        struct Row { const char* name; common::UtcMs windows; common::UtcMs right; int offset; const char* mosque; TimeTrust trust; std::vector<Step> steps; };
        const std::int64_t h = common::kMsPerHour;
        const common::UtcMs bios = at(2010, 1, 1, 0, 0), right = at(2027, 3, 1, 12, 0);
        const TimeTrust good = TimeTrust::Trusted, apart = TimeTrust::Zone;
        const char* b = "Asia/Baghdad"; const char* d = "Asia/Dubai"; const char* l = "Europe/London";
        for (const Row& row : {
                 Row{"Windows' zone right, then wrong, then its clock set back", bios, right, 10800, b, good,
                     {{14400, b, 0, 0, apart, false}, {14400, b, 0, h, apart, false}, {14400, b, -3 * h, 0, TimeTrust::Unset, true}}},
                 Row{"Windows' zone right, then wrong, then right", bios, right, 10800, b, good, {{14400, b, 0, 0, apart, false}, {10800, b, 0, h, good, false}}},
                 Row{"confirmed on a wrong zone behind, put right", bios, right, 0, b, apart, {{10800, b, 0, 0, good, false}, {10800, b, 0, h, good, false}}},
                 Row{"confirmed on a wrong zone ahead, put right", bios, right, 18000, b, apart, {{10800, b, 0, 0, good, false}}},
                 Row{"the mosque's zone wrong, then right", bios, right, 10800, d, apart, {{10800, b, 0, 0, good, false}}},
                 Row{"the mosque's zone right, then wrong", bios, right, 10800, b, good, {{10800, d, 0, 0, apart, false}}},
                 Row{"2010 spring, Windows follows", at(2010, 3, 28, 0, 30), right, 0, l, good, {{3600, l, 0, h, good, false}}},
                 Row{"2010 spring, Windows does not", at(2010, 3, 28, 0, 30), right, 0, l, good, {{0, l, 0, h, apart, false}, {0, l, 0, h, apart, false}}},
                 Row{"2010 autumn, Windows follows", at(2010, 10, 31, 0, 30), right, 3600, l, good, {{0, l, 0, h, good, false}, {0, l, 0, h, good, false}}},
                 Row{"2010 autumn, Windows does not", at(2010, 10, 31, 0, 30), right, 3600, l, good, {{3600, l, 0, h, apart, false}}},
                 Row{"the true spring switch, Windows in January 2010", bios, at(2027, 3, 28, 0, 30), 0, l, good, {{0, l, 0, h, good, false}}},
                 Row{"the true autumn switch, Windows in January 2010", bios, at(2027, 10, 31, 0, 30), 0, l, good, {{0, l, 0, h, good, false}}}}) {
            common::FakeClock clock(row.windows, row.offset);
            MemoryTimeStore store;
            TimeSource ts(clock, zone(row.mosque), kBuild, store);
            QVERIFY2(ts.confirmProposal(ts.proposeFromPhone(row.right).id).ok(), row.name);
            QVERIFY2(ts.read().utc == row.right && trustOf(ts.read().warnings) == row.trust, row.name);
            common::UtcMs truth = row.right;
            for (const Step& s : row.steps) {
                clock.advanceMs(s.pass);
                truth = common::plusMs(truth, s.pass);
                clock.setUtc(common::plusMs(clock.nowUtc(), s.setBy));
                clock.setOsOffsetSeconds(s.offset);
                ts.setZone(zone(s.mosque));
                const TimeReading r = ts.read();
                QVERIFY2(trustOf(r.warnings) == s.trust, row.name);
                QCOMPARE(store.onlyThisRun(), !s.ends);
                if (s.ends) continue;
                QVERIFY2(r.utc == truth, row.name);
                QVERIFY2(r.wall == zone(s.mosque).wallAt(truth), row.name);
                QVERIFY2(r.lostAtRestart, row.name);
            }
            store.reload();   // the next start: Windows is in 2010, and that is said first
            TimeSource next(clock, ts.zone(), kBuild, store);
            QVERIFY2(trustOf(next.read().warnings) == TimeTrust::Unset, row.name);
            QVERIFY2(store.correctionUnconfirmed(), row.name);
        }
    }

    void quietWindowIsOneMinuteWhenNotTrusted() {
        for (const bool timedOut : {false, true}) {
            common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);   // Unset: the phone is the only way out without Windows
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const common::UtcMs phone = at(2027, 3, 1, 12, 0);
            QCOMPARE(int(ts.proposeFromPhone(phone).outcome), int(ProposalOutcome::NeedsConfirmation));
            if (timedOut) clock.advanceMs(TimeSource::kProposalLifetimeMs + 1);   // nobody came; the window runs from receipt + 60 s
            else ts.discardProposal();                                           // a stray Enter on «لا»
            QCOMPARE(int(ts.proposeFromPhone(phone).outcome), int(ProposalOutcome::Suppressed));
            clock.advanceMs(TimeSource::kDeclineQuietUntrustedMs - (timedOut ? 1 : 0));
            QCOMPARE(int(ts.proposeFromPhone(phone).outcome), int(ProposalOutcome::Suppressed));   // inclusive, like the 10 minutes
            clock.advanceMs(1);
            QCOMPARE(int(ts.proposeFromPhone(phone).outcome), int(ProposalOutcome::NeedsConfirmation));
        }
    }

    void quietWindowIsTenMinutesWhenTrusted() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const auto ask = [&] { return int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).outcome); };
        QCOMPARE(ask(), int(ProposalOutcome::NeedsConfirmation));
        ts.discardProposal();
        clock.advanceMs(TimeSource::kDeclineQuietUntrustedMs + 1);
        QCOMPARE(ask(), int(ProposalOutcome::Suppressed));
        clock.advanceMs(TimeSource::kDeclineQuietMs - TimeSource::kDeclineQuietUntrustedMs - 1);
        QCOMPARE(ask(), int(ProposalOutcome::Suppressed));
        clock.advanceMs(1);
        QCOMPARE(ask(), int(ProposalOutcome::NeedsConfirmation));
    }

    // Ruling 554: the timers of a proposal run on the monotonic clock. Somebody sets Windows' clock back or forward: they end on time.
    void theQuietWindowEndsOnTimeWhateverHappensToWindowsClock() {
        for (const std::int64_t step : {-common::kMsPerDay, -5 * common::kMsPerMinute, 5 * common::kMsPerMinute, common::kMsPerDay}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const auto ask = [&] { return int(ts.proposeFromPhone(common::plusMs(clock.nowUtc(), 3 * common::kMsPerHour)).outcome); };
            QCOMPARE(ask(), int(ProposalOutcome::NeedsConfirmation));
            ts.discardProposal();
            clock.setUtc(common::plusMs(clock.nowUtc(), step));
            clock.advanceMs(1);
            QCOMPARE(ask(), int(ProposalOutcome::Suppressed));
            clock.advanceMs(TimeSource::kDeclineQuietMs - 1);
            QCOMPARE(ask(), int(ProposalOutcome::Suppressed));
            clock.advanceMs(1);
            QCOMPARE(ask(), int(ProposalOutcome::NeedsConfirmation));
        }
    }

    void theSixtySecondsEndOnTimeWhateverHappensToWindowsClock() {
        for (const std::int64_t step : {-common::kMsPerDay, -30 * common::kMsPerSecond, 30 * common::kMsPerSecond, common::kMsPerDay}) {
            for (const bool late : {false, true}) {
                common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
                MemoryTimeStore store;
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                const common::UtcMs phone = at(2027, 3, 1, 15, 0);
                const TimeProposal p = ts.proposeFromPhone(phone);
                clock.setUtc(common::plusMs(clock.nowUtc(), step));
                clock.advanceMs(TimeSource::kProposalLifetimeMs + (late ? 1 : 0));
                const common::Status s = ts.confirmProposal(p.id);
                QCOMPARE(s.ok(), !late);
                if (late) {
                    QCOMPARE(QString::fromStdString(s.error().code), QStringLiteral("time.proposal_expired"));
                    continue;
                }
                // what was confirmed is the phone's time, not the phone's time plus the step
                QCOMPARE(ts.read().utc.ms, phone.ms + TimeSource::kProposalLifetimeMs);
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
            }
        }
    }

    void anAckOnlyQuestionDoesNotOutliveTheTimeItWasAbout() {
        // The phone agreed with 12:00; then Windows was set an hour on. «نعم» to the old question must not confirm 13:00.
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeProposal p = ts.proposeFromPhone(clock.nowUtc());
        QVERIFY(p.ackOnly);
        clock.setUtc(at(2027, 3, 1, 13, 0));
        QCOMPARE(QString::fromStdString(ts.confirmProposal(p.id).error().code), QStringLiteral("time.proposal_expired"));
        QVERIFY(!ts.hasPendingProposal());
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
        QCOMPARE(store.lastSeen()->ms, at(2027, 6, 1, 0, 0).ms);
    }

    // Ruling 564: one rule, valid through 60 s inclusive. This is the core's side; the remote server's own timer has to keep the same boundary.
    void aProposalIsValidAtExactlySixtySeconds() {
        for (const bool ackOnly : {false, true}) {
            for (const std::int64_t age : {std::int64_t(60000), std::int64_t(60001)}) {
                common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
                MemoryTimeStore store;
                if (ackOnly) QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                const TimeProposal p = ts.proposeFromPhone(ackOnly ? clock.nowUtc() : at(2027, 3, 1, 15, 0));
                QCOMPARE(p.ackOnly, ackOnly);
                clock.advanceMs(age);
                const common::Status s = ts.confirmProposal(p.id);
                QCOMPARE(s.ok(), age == 60000);
                if (!s.ok()) QCOMPARE(QString::fromStdString(s.error().code), QStringLiteral("time.proposal_expired"));
            }
        }
    }

    // Ruling 564: the phone agreed with the time shown. The answer holds while that time is less than 2 minutes from the phone's, either way.
    void anAckOnlyQuestionHoldsUntilTheTimeHasMovedTwoMinutes() {
        const std::int64_t limit = 2 * common::kMsPerMinute;
        for (const std::int64_t moved : {limit - 1, -(limit - 1), limit, -limit}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const TimeProposal p = ts.proposeFromPhone(clock.nowUtc());
            QVERIFY(p.ackOnly);
            clock.advanceMs(30000);   // the time that passes is not a move: the phone's clock went on as well
            clock.setUtc(common::plusMs(clock.nowUtc(), moved));
            const common::Status s = ts.confirmProposal(p.id);
            const bool holds = moved > -limit && moved < limit;
            QCOMPARE(s.ok(), holds);
            QVERIFY(!ts.hasPendingProposal());
            QCOMPARE(store.lastSeen()->ms, holds ? clock.nowUtc().ms : at(2027, 6, 1, 0, 0).ms);
            QVERIFY(trustOf(ts.read().warnings) == (holds ? TimeTrust::Trusted : TimeTrust::Doubt));
            if (!holds) QCOMPARE(QString::fromStdString(s.error().code), QStringLiteral("time.proposal_expired"));
        }
    }

    void corruptStoreValuesAreIgnored() {
        // A corrupt persisted file must not overflow the arithmetic or shift the time (sanitizer build).
        class CorruptStore final : public TimeStore {
        public:
            std::optional<common::UtcMs> lastSeen() const override { return common::UtcMs{INT64_MIN}; }
            common::Status setLastSeen(common::UtcMs) override { return {}; }
            SavedTime saved() const override { return tied(INT64_MAX); }
            bool onlyThisRun() const override { return false; }
            void endPerRun() override {}
            void keep(const SavedTime&, bool) override {}
            void moveLastSeenBack(common::UtcMs) override {}
            void jumpJudged() override {}
            common::Status confirmTime(const SavedTime&, common::UtcMs) override { return {}; }
        } store;
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 0).ms);
        QCOMPARE(r.correctionMs, std::int64_t(0));
        // ignored, but not silently: a confirmed correction was lost (ruling 97)
        QCOMPARE(r.warnings, unsigned(kTimeWarningCorrectionUnconfirmed) | unsigned(kTimeWarningBeforeLastSeen));
        QCOMPARE(int(ts.proposeFromPhone(at(2027, 3, 1, 13, 0)).outcome), int(ProposalOutcome::NeedsConfirmation));
    }

    // Ruling 549: one function says how far the time is trusted. All 16 combinations of the four bits, in the order of the header's table.
    void everyCombinationOfWarningsHasItsTrust() {
        using T = TimeTrust;
        // index = bits: 1 zone, 2 before the build, 4 before last seen, 8 correction unconfirmed
        const T expected[16] = {T::Trusted, T::Zone,  T::Unset, T::Unset, T::Doubt, T::Doubt, T::Unset, T::Unset,
                                T::Doubt,   T::Doubt, T::Unset, T::Unset, T::Doubt, T::Doubt, T::Unset, T::Unset};
        for (unsigned bits = 0; bits < 16; ++bits) QVERIFY2(trustOf(bits) == expected[bits], qPrintable(QString::number(int(bits))));
        QVERIFY(trustOf(1u << 4) == T::Doubt);   // a bit added later is never read as a confirmed time
        static_assert(trustOf(kTimeWarningNone) == T::Trusted, "usable at compile time");
    }

    // ---- The interface of the screen that asks (ruling 602; core/time/README.md) ---------------------------------------------------------

    void theReadingSaysWhichQuestionIsUp() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.read().question == TimeQuestion::None);
        clock.setOsOffsetSeconds(18000);   // a zone warning is not a question
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Zone);
        QVERIFY(ts.read().question == TimeQuestion::None);
        clock.setOsOffsetSeconds(10800);          // the zones agree again, and a plain wall has moved
        QVERIFY(ts.read().question == TimeQuestion::ZoneChanged);
        QVERIFY(ts.read().wallBeforeChange.has_value());
        QVERIFY(ts.acknowledgeClock().ok());
        QVERIFY(store.setLastSeen(at(2027, 6, 1, 0, 0)).ok());
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        QVERIFY(!ts.read().windowsWall);          // the wall and Windows agree: one time to show
        QVERIFY(!ts.read().wallBeforeChange);
        QVERIFY(ts.acknowledgeClock().ok());
        QVERIFY(ts.read().question == TimeQuestion::None);
        clock.setUtc(at(2010, 1, 1, 0, 0));       // before the build wins over the stamp
        QVERIFY(ts.read().question == TimeQuestion::BeforeBuild);
        QVERIFY(!ts.read().windowsWall);
    }

    void theWallAndWindowsAreBothGivenWhenTheyDifferByTwoMinutes() {
        const std::int64_t limit = 2 * common::kMsPerMinute;
        for (const std::int64_t correction : {limit - 1, limit, 1 - limit, -limit, 3 * common::kMsPerDay}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            store.put(tied(correction));
            const bool differ = correction >= limit || correction <= -limit;
            store.reload();   // no stamp beside it: nothing says that Windows was not started since, so whatever differs is asked about
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const TimeReading r = ts.read();
            QVERIFY(r.question == (differ ? TimeQuestion::Confirm : TimeQuestion::None));
            QCOMPARE(r.windowsWall.has_value(), differ);
            if (!differ) continue;
            QVERIFY(*r.windowsWall != r.wall);
            QVERIFY(ts.useWindowsTime().ok());
            QVERIFY(ts.read().wall == *r.windowsWall);   // the button does what the line promised
            QVERIFY(!ts.read().windowsWall);
        }
    }

    void windowsTimeIsNotOfferedBeforeTheBuild() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        QVERIFY(ts.read().question == TimeQuestion::None);
        QVERIFY(!ts.read().windowsWall);
    }

    void gapWallIsReported() {
        // Windows shows 02:30 on the spring-forward night (a time the bundled rules say does not exist).
        common::CivilDateTime w;
        w.date = common::CivilDate{2026, 3, 8};
        w.hour = 2;
        w.minute = 30;
        common::FakeClock clock(common::plusMs(common::utcMsFromUtcFields(w), 18000 * common::kMsPerSecond), -18000);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("America/New_York"), at(2026, 1, 1, 0, 0), store);
        const TimeReading r = ts.read();
        QCOMPARE(int(r.osWallKind), int(WallKind::Gap));
        QVERIFY(r.warnings & kTimeWarningOsOffsetDisagrees);
        QCOMPARE(r.utc.ms, at(2026, 3, 8, 7, 30).ms);
        QCOMPARE(r.wall.hour, 3);
    }

    // ---- A set clock on every wall (M-J plan, ruling 854): the case table -----------------------------------------------------------

    void aSmallSetAsksNothing() {
        const std::int64_t limit = TimeSource::kIgnoreBelowMs;
        for (const bool phone : {false, true}) {
            for (const std::int64_t step : {30 * common::kMsPerSecond, -30 * common::kMsPerSecond, limit - 1, 1 - limit}) {
                common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
                MemoryTimeStore store;
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                startWall(clock, ts, phone);
                const std::int64_t before = ts.read().utc.ms;
                setBy(clock, step);
                const TimeReading r = ts.read();
                QVERIFY(!ts.lastJump());
                QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
                QCOMPARE(r.utc.ms, before + step);   // ruling 12: the wall follows a step of seconds
                QVERIFY(!store.correctionUnconfirmed());
            }
        }
    }

    void aTimeServiceStepUnderAPhoneTimeIsAbsorbed() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);   // Windows 5 minutes behind
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, true, 5 * common::kMsPerMinute);
        setBy(clock, 5 * common::kMsPerMinute);                   // the time service puts Windows right
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 6).ms);             // the wall did not move
        QCOMPARE(store.saved().tiedMs.value_or(-1), std::int64_t(0));
        QCOMPARE(r.correctionMs, std::int64_t(0));
        QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
        QVERIFY(!store.correctionUnconfirmed());
        QVERIFY(!r.windowsWall);
        QVERIFY(ts.lastJump());
        QCOMPARE(ts.lastJump()->stepMs, 5 * common::kMsPerMinute);
        QVERIFY(ts.lastJump()->outcome == ClockJump::Outcome::Absorbed);
    }

    void aStepOfTenMinutesOnAPlainWallAsksOnce() {
        for (const bool acknowledged : {false, true}) {   // nothing saved, or Windows' own time confirmed
            for (const std::int64_t step : {TimeSource::kPlainJumpAsksMs, -TimeSource::kPlainJumpAsksMs, 3 * common::kMsPerHour, -3 * common::kMsPerHour}) {
                common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
                MemoryTimeStore store;
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                if (acknowledged) QVERIFY(ts.acknowledgeClock().ok());
                startWall(clock, ts, false);
                const std::int64_t stamp = store.lastSeen()->ms;
                setBy(clock, step);
                const TimeReading r = ts.read();
                QCOMPARE(r.utc.ms, clock.nowUtc().ms);   // a plain wall follows Windows
                QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);
                QVERIFY(r.question == TimeQuestion::Confirm);
                QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Asked);
                QCOMPARE(ts.lastJump()->stepMs, step);
                clock.advanceMs(11 * common::kMsPerMinute);
                ts.read();
                QCOMPARE(store.lastSeen()->ms, stamp);   // the stamp is frozen while it is asked
                QVERIFY(ts.acknowledgeClock().ok());
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
            }
        }
    }

    void aStepUnderTenMinutesOnAPlainWallOnlyLogs() {
        const std::int64_t limit = TimeSource::kPlainJumpAsksMs;
        for (const std::int64_t step : {TimeSource::kIgnoreBelowMs, -TimeSource::kIgnoreBelowMs, limit - 1, 1 - limit}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, false);
            setBy(clock, step);
            const TimeReading r = ts.read();
            QCOMPARE(r.utc.ms, clock.nowUtc().ms);
            QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
            QVERIFY(!store.correctionUnconfirmed());
            QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Logged);
            QCOMPARE(ts.lastJump()->stepMs, step);
        }
    }

    void anOperatorSetUnderAPhoneTimeIsAbsorbedBothWays() {
        for (const std::int64_t step : {3 * common::kMsPerHour, -3 * common::kMsPerHour, common::kMsPerDay, -common::kMsPerDay}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, true);
            const std::int64_t shown = ts.read().utc.ms;
            setBy(clock, step);
            const TimeReading r = ts.read();
            QCOMPARE(r.utc.ms, shown);
            QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
            QVERIFY(!r.lostAtRestart);
            QCOMPARE(store.saved().tiedMs.value_or(0), common::kMsPerHour - step);
            QCOMPARE(store.saved().correctionMs, common::kMsPerHour - step);
            QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Absorbed);
            store.reload();   // and the next start shows the same time (a correction of a day or more with the question, ruling 378)
            TimeSource next(clock, zone("Asia/Baghdad"), kBuild, store);
            QCOMPARE(next.read().utc.ms, shown);
        }
    }

    void anAbsorbedStepShowsWindowsTimeBesideTheWall() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        const Zone baghdad = zone("Asia/Baghdad");
        TimeSource ts(clock, baghdad, kBuild, store);
        startWall(clock, ts, true, 5 * common::kMsPerMinute);
        setBy(clock, 30 * common::kMsPerMinute);
        const TimeReading r = ts.read();
        QVERIFY(r.question == TimeQuestion::None);
        QVERIFY(r.windowsWall.has_value());
        QVERIFY(*r.windowsWall == baghdad.wallAt(clock.nowUtc()));
    }

    void aForwardSetOnAPlainWallFreezesTheStamp() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        clock.advanceMs(11 * common::kMsPerMinute);
        ts.read();
        QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 12, 11).ms);
        setBy(clock, common::kMsPerDay);
        for (int i = 0; i < 6; ++i) {
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
            clock.advanceMs(11 * common::kMsPerMinute);
        }
        QCOMPARE(store.lastSeen()->ms, at(2027, 3, 1, 12, 11).ms);   // a day ahead never becomes the stamp unasked
    }

    void aSetClockEndsAPerRunCorrection() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        QVERIFY(store.onlyThisRun());
        setBy(clock, 3 * common::kMsPerHour);
        const TimeReading r = ts.read();
        QVERIFY(!store.onlyThisRun());   // ruling 613, unchanged
        QVERIFY(store.correctionUnconfirmed());
        QVERIFY(trustOf(r.warnings) == TimeTrust::Unset);
        QVERIFY(!ts.lastJump());         // leaving a time of this run only is not judged again
    }

    void aClockSetBelowTheBuildOnAPlainWallIsUnsetThenAsked() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, false);
        clock.setUtc(at(2010, 1, 1, 0, 0));
        QVERIFY(ts.read().question == TimeQuestion::BeforeBuild);
        QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Asked);
        clock.setUtc(at(2027, 3, 1, 12, 5));   // put right
        const TimeReading r = ts.read();
        QVERIFY(r.question == TimeQuestion::Confirm);
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 5).ms);
        QCOMPARE(ts.lastJump()->number, std::uint64_t(1));   // leaving Unset is not a second jump
        QVERIFY(ts.acknowledgeClock().ok());
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
    }

    void aSetBelowTheBuildUnderAPhoneTimeKeepsTheTimeForThisRun() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, true);
        const std::int64_t shown = ts.read().utc.ms;
        clock.setUtc(at(2010, 1, 1, 0, 0));
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, shown);
        QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
        QVERIFY(r.lostAtRestart);             // ruling 546: Windows is before the build, so it holds for this run only
        QVERIFY(store.saved().perRun);
        QVERIFY(!r.tied);
        QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Absorbed);
        store.reload();
        TimeSource next(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(trustOf(next.read().warnings) == TimeTrust::Unset);   // dropped at the next start, never silently
    }

    void aSetBelowTheBuildUnderAPhoneTimeEndsWhenWindowsIsPutRight() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, true);
        clock.setUtc(at(2010, 1, 1, 0, 0));
        QVERIFY(ts.read().lostAtRestart);
        clock.setUtc(at(2027, 3, 1, 12, 30));
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 30).ms);   // ruling 613: Windows' time, with the question
        QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);
        QVERIFY(!r.lostAtRestart);
        QCOMPARE(ts.lastJump()->number, std::uint64_t(1));
    }

    // Ruling 854: the time service or the operator repairing a dead battery's date is not a jump; the result is exactly 1.0.3's. The tied form too
    // (M-J plan 2.3): a kept tie with Windows before the build is read after a dead battery, and in Doubt already.
    void leavingUnsetIsNotAJump() {
        // the wall: plain; a tie of a day or more (afterReload asks about it, ruling 378); a small tie (5 minutes: Unset while Windows is
        // before the build, and Windows plus the tie, asked about, once Windows is repaired: the PC was started since the tie was confirmed)
        enum class Wall { Plain, LargeTie, SmallTie };
        for (const Wall wall : {Wall::Plain, Wall::LargeTie, Wall::SmallTie}) {
            common::FakeClock clock(at(2010, 1, 1, 0, 5), 10800);
            MemoryTimeStore store;
            const std::int64_t tie = wall == Wall::LargeTie ? common::diffMs(at(2027, 3, 1, 12, 0), at(2010, 1, 1, 0, 0))
                                   : wall == Wall::SmallTie ? 5 * common::kMsPerMinute : 0;
            if (wall != Wall::Plain) {
                store.put(tied(tie));
                store.reload();
            }
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            const TimeTrust before = trustOf(ts.read().warnings);
            QVERIFY(before == (wall == Wall::LargeTie ? TimeTrust::Doubt : TimeTrust::Unset));
            clock.advanceMs(common::kMsPerMinute);
            clock.setUtc(at(2027, 3, 1, 12, 0));
            const TimeReading r = ts.read();
            QVERIFY(!ts.lastJump());
            QVERIFY(trustOf(r.warnings) == (wall == Wall::Plain ? TimeTrust::Trusted : TimeTrust::Doubt));
            QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 0).ms + tie);
            if (wall != Wall::Plain) QCOMPARE(store.saved().tiedMs.value_or(0), tie);
        }
    }

    // Ruling 854 as amended for 1.0.6 (E-2): a person was sent to set Windows' clock while the wall was Unset, so the set that ends Unset is asked about
    // once. Without expectManualSet() nothing changes (leavingUnsetIsNotAJump above).
    void aManualSetThatLeavesUnsetIsAsked() {
        // awake; a sleep Windows reports; a sleep only the ticks show: asking is the safe side in all three
        enum class Sleep { None, Event, Ticks };
        for (const bool smallTie : {false, true}) {
            for (const Sleep sleep : {Sleep::None, Sleep::Event, Sleep::Ticks}) {
                common::FakeClock clock(at(2010, 1, 1, 0, 5), 10800);
                MemoryTimeStore store;
                const std::int64_t tie = smallTie ? 5 * common::kMsPerMinute : 0;
                if (smallTie) {
                    store.put(tied(tie));
                    store.reload();
                }
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                int heard = 0;
                ts.setJumpObserver([&heard](const ClockJump&) { ++heard; });
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Unset);
                ts.expectManualSet();
                clock.advanceMs(common::kMsPerMinute);
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Unset);   // the flag itself asks nothing
                QVERIFY(!store.saved().unconfirmed);
                if (sleep == Sleep::Event) {
                    ts.powerEvent(TimeSource::PowerEvent::Suspend);
                    ts.powerEvent(TimeSource::PowerEvent::Resume);
                }
                if (sleep == Sleep::Ticks) clock.sleepMs(10 * common::kMsPerMinute, false, true);
                clock.setUtc(at(2027, 4, 1, 12, 0));   // a month too far: nothing on the PC can tell
                const TimeReading r = ts.read();
                QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);
                QVERIFY(r.question == TimeQuestion::Confirm);
                QCOMPARE(r.utc.ms, at(2027, 4, 1, 12, 0).ms + tie);          // the saved tie is not moved by the set
                QCOMPARE(store.saved().tiedMs.has_value(), smallTie);
                QCOMPARE(store.saved().tiedMs.value_or(0), tie);
                QVERIFY(!store.lastSeen());                                  // a time nobody confirmed moves no stamp
                QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Asked);
                QCOMPARE(heard, 1);

                {   // a restart before the answer still asks
                    MemoryTimeStore next;
                    next.put(store.saved());
                    next.reload();
                    TimeSource after(clock, zone("Asia/Baghdad"), kBuild, next);
                    QVERIFY(trustOf(after.read().warnings) == TimeTrust::Doubt);
                }
                QVERIFY(ts.acknowledgeClock().ok());   // one answer ends it
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
                clock.setUtc(at(2010, 1, 1, 0, 0));    // the flag was for one set: the next repair, by the time service, is silent again
                ts.read();
                QVERIFY(ts.lastJump()->number == std::uint64_t(2));
                if (smallTie) store.put(tied(tie));   // two statements, not a conditional: GCC 8's -Wmaybe-uninitialized (time_tab_support.h, wallIf)
                else store.put(SavedTime{});
                clock.setUtc(at(2027, 4, 1, 12, 30));
                QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
                QCOMPARE(ts.lastJump()->number, std::uint64_t(2));
            }
        }
    }

    void aManualSetStillBeforeTheBuildKeepsTheFlag() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        ts.expectManualSet();
        clock.setUtc(at(2017, 3, 1, 12, 0));   // a wrong year
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Unset);
        QVERIFY(!ts.lastJump() && !store.saved().unconfirmed);
        clock.setUtc(at(2027, 3, 1, 12, 0));
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Doubt);
    }

    /// Raised only while Unset: asked for in any other trust it does nothing, so a dead battery later in the same run is repaired in silence as before.
    void aManualSetIsExpectedOnlyWhileUnset() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
        ts.expectManualSet();
        clock.setUtc(at(2010, 1, 1, 0, 0));
        ts.read();
        store.put(SavedTime{});
        clock.setUtc(at(2027, 3, 1, 12, 5));
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
    }

    /// A phone's time of this run only is ended by ruling 613, flag or not: the question is the one it always left, and no jump is counted.
    void aManualSetUnderATimeOfThisRunOnlyIsRuling613s() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        ts.expectManualSet();
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        QVERIFY(store.onlyThisRun());
        clock.setUtc(at(2027, 3, 1, 12, 30));
        const TimeReading r = ts.read();
        QCOMPARE(r.utc.ms, at(2027, 3, 1, 12, 30).ms);
        QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);
        QVERIFY(!ts.lastJump());
    }

    void aSecondJumpAsksNoSecondQuestion() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, false);
        setBy(clock, common::kMsPerHour);
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        setBy(clock, common::kMsPerHour);
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        QCOMPARE(ts.lastJump()->number, std::uint64_t(2));
        QVERIFY(ts.acknowledgeClock().ok());   // one answer ends it
        QVERIFY(ts.read().question == TimeQuestion::None);
    }

    void aSuspendIsNeverAJumpForward() {
        for (const bool phone : {false, true}) {
            for (const bool event : {true, false}) {   // the power event came, or only the ticks say it
                common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
                MemoryTimeStore store;
                TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
                startWall(clock, ts, phone);
                const std::int64_t shown = ts.read().utc.ms;
                if (event) ts.powerEvent(TimeSource::PowerEvent::Suspend);
                clock.sleepMs(8 * common::kMsPerHour, false, true);
                if (event) ts.powerEvent(TimeSource::PowerEvent::Resume);
                const TimeReading r = ts.read();
                QVERIFY(!ts.lastJump());
                QCOMPARE(r.utc.ms, shown + 8 * common::kMsPerHour);   // the morning after, as the hardware clock says
                QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
            }
        }
    }

    // D1: either power event raises the flag; it ends only after the first pair judged after a Resume, in either order of the events and the readings.
    void theSuspendFlagLivesUntilThePairAfterTheResume() {
      for (const bool phone : {false, true}) {   // plain, and tied (ruling 859 M3)
        for (const bool resumeFirst : {true, false}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, phone);
            ts.powerEvent(TimeSource::PowerEvent::Suspend);
            clock.sleepMs(common::kMsPerHour, false, false);   // neither counter saw the sleep: only the flag knows
            if (resumeFirst) {
                ts.powerEvent(TimeSource::PowerEvent::Resume);
                ts.read();
            } else {
                ts.read();                                     // the Suspend alone holds it
                QVERIFY(!ts.lastJump());
                ts.powerEvent(TimeSource::PowerEvent::Resume);
                clock.sleepMs(common::kMsPerHour, false, false);
                ts.read();                                     // the pair after the Resume: judged as suspended
            }
            QVERIFY(!ts.lastJump());
            QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
            const std::int64_t shown = ts.read().utc.ms;
            setBy(clock, 30 * common::kMsPerMinute);           // the flag is down: an ordinary set is a jump again (not the phone's 1 h: the tie stays nonzero)
            const TimeReading r = ts.read();
            QVERIFY(ts.lastJump());
            if (phone) {                                       // absorbed, and silent: no sleep came between this pair
                QVERIFY(ts.lastJump()->outcome == ClockJump::Outcome::Absorbed);
                QCOMPARE(r.utc.ms, shown);
                QVERIFY(r.question == TimeQuestion::None);
            } else {
                QVERIFY(r.question == TimeQuestion::Confirm);
            }
        }
        // a Suspend never followed by a Resume: no forward step is judged
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, phone);
        ts.powerEvent(TimeSource::PowerEvent::Suspend);
        for (int i = 0; i < 3; ++i) {
            ts.read();
            setBy(clock, common::kMsPerHour);
        }
        QVERIFY(!ts.lastJump());
        setBy(clock, -3 * common::kMsPerHour);   // a step back is judged whatever the flag says, and asked
        QVERIFY(ts.read().question == TimeQuestion::Confirm);
        QVERIFY(ts.lastJump()->outcome == (phone ? ClockJump::Outcome::AbsorbedAsked : ClockJump::Outcome::Asked));
      }
    }

    void aReadingBeforeTheResumeEventIsJudgedByTheTicks() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, false);
        clock.sleepMs(common::kMsPerHour, false, true);   // no event yet: the ticks say it
        ts.read();
        QVERIFY(!ts.lastJump());
        ts.powerEvent(TimeSource::PowerEvent::Resume);    // late: the next pair is judged as suspended
        setBy(clock, common::kMsPerHour);
        ts.read();
        QVERIFY(!ts.lastJump());
        setBy(clock, common::kMsPerHour);                 // and the one after it is not
        ts.read();
        QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::Asked);
    }

    void daysOfHibernationAskNothingAndShowTheNewDay() {
        for (const bool phone : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, phone);
            const TimeReading before = ts.read();
            ts.powerEvent(TimeSource::PowerEvent::Suspend);
            clock.sleepMs(3 * common::kMsPerDay, false, true);
            ts.powerEvent(TimeSource::PowerEvent::Resume);
            const TimeReading r = ts.read();
            QCOMPARE(r.utc.ms, before.utc.ms + 3 * common::kMsPerDay);
            QVERIFY(r.wall.date == common::addDays(before.wall.date, 3));   // the new day shows (CivilDate: y, m, d)
            QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
            QVERIFY(!ts.lastJump());
        }
    }

    void aClockBehindAfterAResumeAsksAndIsNotSilent() {
        for (const bool phone : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, phone);
            ts.powerEvent(TimeSource::PowerEvent::Suspend);
            clock.sleepMs(common::kMsPerHour, false, true);
            setBy(clock, -3 * common::kMsPerHour);   // the hardware clock woke 2 hours behind where it slept
            ts.powerEvent(TimeSource::PowerEvent::Resume);
            const TimeReading r = ts.read();
            QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);
            QVERIFY(ts.lastJump());
            QVERIFY(ts.lastJump()->outcome == (phone ? ClockJump::Outcome::AbsorbedAsked : ClockJump::Outcome::Asked));
        }
    }

    void aBackwardStepWithTheTicksApartIsASuspendWhateverTheFlagSays() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, true);
        const std::int64_t shown = ts.read().utc.ms;
        clock.sleepMs(common::kMsPerHour, false, true);   // no event at all
        setBy(clock, -3 * common::kMsPerHour);
        const TimeReading r = ts.read();
        QVERIFY(ts.lastJump() && ts.lastJump()->outcome == ClockJump::Outcome::AbsorbedAsked);
        QCOMPARE(r.utc.ms, shown);   // absorbed, so the wall stays where it was when the PC went to sleep ...
        QVERIFY(trustOf(r.warnings) == TimeTrust::Doubt);   // ... and is asked about, never silent
    }

    void aZoneChangeIsNotAJump() {
        for (const bool phone : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, phone);
            clock.setOsOffsetSeconds(14400);
            ts.read();
            ts.setZone(zone("Asia/Dubai"));
            ts.read();
            QVERIFY(!ts.lastJump());
        }
    }

    void aSummerTimeSwitchIsNotAJump() {
        const Zone london = zone("Europe/London");
        common::FakeClock clock(at(2027, 3, 28, 0, 30), 0);
        MemoryTimeStore store;
        TimeSource ts(clock, london, kBuild, store);
        for (int i = 0; i < 12; ++i) {
            ts.read();
            clock.advanceMs(10 * common::kMsPerMinute);
            clock.setOsOffsetSeconds(london.offsetSecondsAt(clock.nowUtc()));
        }
        QVERIFY(!ts.lastJump());
        QVERIFY(trustOf(ts.read().warnings) == TimeTrust::Trusted);
    }

    void aClockAndZoneSetTogetherAskOnce() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 0);   // Windows on +0, the mosque on +3: a zone warning
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.acknowledgeClock().ok());
        ts.read();
        clock.advanceMs(common::kMsPerMinute);
        setBy(clock, -3 * common::kMsPerHour);
        clock.setOsOffsetSeconds(10800);
        const TimeReading r = ts.read();
        QVERIFY(r.question == TimeQuestion::Confirm || r.question == TimeQuestion::ZoneChanged);
        QVERIFY(ts.acknowledgeClock().ok());   // one answer for both
        QVERIFY(ts.read().question == TimeQuestion::None);
    }

    void aJumpLeavesAPendingProposalToItsOwnRules() {
        for (const bool phone : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, phone);
            const common::UtcMs right = common::plusMs(clock.nowUtc(), 3 * common::kMsPerHour);
            const TimeProposal p = ts.proposeFromPhone(right);
            QCOMPARE(int(p.outcome), int(ProposalOutcome::NeedsConfirmation));
            setBy(clock, common::kMsPerHour);
            ts.read();
            QVERIFY(ts.lastJump());
            QVERIFY(ts.hasPendingProposal());
            clock.advanceMs(TimeSource::kProposalLifetimeMs - 1000);
            QVERIFY(ts.confirmProposal(p.id).ok());
            QCOMPARE(ts.read().utc.ms, right.ms + TimeSource::kProposalLifetimeMs - 1000);
        }
    }

    void aConfirmedPhoneTimeIsNotAJump() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        startWall(clock, ts, true, 3 * common::kMsPerHour);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(common::plusMs(ts.read().utc, -2 * common::kMsPerHour)).id).ok());
        ts.read();
        QVERIFY(!ts.lastJump());   // the wall moved; Windows did not
    }

    // M4: a step that would carry a tie past the bound every saved value is held to (400 years) is not absorbed; nothing kept changes, and the
    // judgement says so (ClockJump::Outcome::NotAbsorbed, which the app's jump line prints: Phase 2) instead of returning without a word.
    void aStepThatWouldMakeATieAbsurdIsNotAbsorbedAndSaysSo() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        const std::int64_t tie = 400LL * 366 * common::kMsPerDay - common::kMsPerHour;
        store.put(tied(tie));
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        ts.read();
        clock.advanceMs(common::kMsPerMinute);
        ts.read();
        setBy(clock, -2 * common::kMsPerHour);
        ts.read();
        QVERIFY(ts.lastJump());
        QVERIFY(ts.lastJump()->outcome == ClockJump::Outcome::NotAbsorbed);
        QCOMPARE(ts.lastJump()->stepMs, -2 * common::kMsPerHour);
        QCOMPARE(store.saved().tiedMs.value_or(0), tie);
    }

    // Phase 2: the app logs every judged jump through one observer, each outcome by its own name (M4: NotAbsorbed included).
    void theJumpObserverHearsEveryJudgedJumpOnce() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        std::vector<ClockJump> heard;
        ts.setJumpObserver([&heard](const ClockJump& j) { heard.push_back(j); });
        startWall(clock, ts, false);
        setBy(clock, 5 * common::kMsPerMinute);
        ts.read();
        ts.read();   // the same pair is not judged twice
        setBy(clock, -3 * common::kMsPerHour);
        ts.read();
        clock.advanceMs(common::kMsPerMinute);
        ts.read();   // time passing is no jump
        QCOMPARE(int(heard.size()), 2);
        QVERIFY(heard[0].outcome == ClockJump::Outcome::Logged);
        QCOMPARE(heard[0].number, std::uint64_t(1));
        QVERIFY(heard[1].outcome == ClockJump::Outcome::Asked);
        QCOMPARE(heard[1].stepMs, -3 * common::kMsPerHour);
        QCOMPARE(heard[1].number, ts.lastJump()->number);
        ts.setJumpObserver(nullptr);   // and none may be set
        setBy(clock, common::kMsPerHour);
        ts.read();
        QCOMPARE(int(heard.size()), 2);
        // the absurd tie is heard too
        common::FakeClock c2(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore s2;
        s2.put(tied(400LL * 366 * common::kMsPerDay - common::kMsPerHour));
        TimeSource t2(c2, zone("Asia/Baghdad"), kBuild, s2);
        std::vector<ClockJump> h2;
        t2.setJumpObserver([&h2](const ClockJump& j) { h2.push_back(j); });
        t2.read();
        setBy(c2, -2 * common::kMsPerHour);
        t2.read();
        QCOMPARE(int(h2.size()), 1);
        QVERIFY(h2[0].outcome == ClockJump::Outcome::NotAbsorbed);
    }

    void everyJumpOutcomeHasItsOwnName() {
        const ClockJump::Outcome all[] = {ClockJump::Outcome::Absorbed, ClockJump::Outcome::AbsorbedAsked, ClockJump::Outcome::Asked,
                                          ClockJump::Outcome::NotAbsorbed, ClockJump::Outcome::Logged};
        QStringList names;
        for (const ClockJump::Outcome o : all) names << QString::fromLatin1(outcomeName(o));
        QCOMPARE(names, (QStringList{"Absorbed", "AbsorbedAsked", "Asked", "NotAbsorbed", "Logged"}));   // the probe's J lines and the app's log
    }

    void aClockThatIsNotRealTimeJudgesNoJump() {
        for (const bool phone : {false, true}) {
            common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
            clock.setJudgesJumps(false);
            MemoryTimeStore store;
            TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
            startWall(clock, ts, phone);
            const std::int64_t shown = ts.read().utc.ms;
            setBy(clock, common::kMsPerHour);
            const TimeReading r = ts.read();
            QVERIFY(!ts.lastJump());
            QCOMPARE(r.utc.ms, shown + common::kMsPerHour);   // 1.0.3: the wall follows
            QVERIFY(trustOf(r.warnings) == TimeTrust::Trusted);
        }
        // ruling 613 is not the new judgement: it still ends a time of this run only
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 10800);
        clock.setJudgesJumps(false);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        setBy(clock, common::kMsPerHour);
        ts.read();
        QVERIFY(!store.onlyThisRun());
    }

    // ---- Item 69: the stamp follows a corrected place back ----------------------------------------------------------------------------

    void aCorrectedPlaceThatMovesAPlainWallBackAsksNothing() {
        for (const bool old : {false, true}) {   // plain, and a file of 1.0.0-1.0.2 (no zoneDiffMs: the early return of setZone)
            const common::UtcMs windows = at(2027, 3, 1, 12, 0);
            common::FakeClock clock(windows, 14400);
            MemoryTimeStore store;
            if (old) {
                SavedTime s;
                s.correctionMs = 5 * common::kMsPerMinute;
                store.put(s);
                store.reload();
                QVERIFY(store.setLastSeen(windows).ok());
            }
            TimeSource ts(clock, zone("Asia/Dubai"), kBuild, store);
            ts.read();
            const std::int64_t stamp = store.lastSeen()->ms;
            clock.advanceMs(common::kMsPerMinute);
            ts.read();
            ts.setZone(zone("Asia/Karachi"));   // Windows' +4 wall fields read on +5: the wall moves an hour back
            QCOMPARE(store.lastSeen()->ms, stamp - common::kMsPerHour);
            const TimeReading r = ts.read();
            QVERIFY(!(r.warnings & kTimeWarningBeforeLastSeen) || old);
            if (!old) {
                QVERIFY(trustOf(r.warnings) == TimeTrust::Zone);
                QVERIFY(r.question == TimeQuestion::None);
            }
        }
    }

    void aCorrectedPlaceNeverMovesTheStampForward() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 14400);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Dubai"), kBuild, store);
        ts.read();
        const std::int64_t stamp = store.lastSeen()->ms;
        const int writes = store.lastSeenWrites;
        ts.setZone(zone("Asia/Riyadh"));   // the wall moves an hour forward
        QCOMPARE(store.lastSeen()->ms, stamp);
        QCOMPARE(store.lastSeenWrites, writes);
    }

    void aCorrectedPlaceLeavesAnEarlierBackSetAsked() {
        const common::UtcMs windows = at(2027, 3, 1, 12, 0);
        common::FakeClock clock(windows, 14400);
        MemoryTimeStore store;
        {
            TimeSource ts(clock, zone("Asia/Dubai"), kBuild, store);
            ts.read();
        }
        clock.setUtc(common::plusMs(windows, -3 * common::kMsPerHour));   // the next start finds Windows 3 hours back
        TimeSource ts(clock, zone("Asia/Dubai"), kBuild, store);
        QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);
        ts.setZone(zone("Asia/Karachi"));
        QCOMPARE(store.lastSeen()->ms, windows.ms - common::kMsPerHour);
        QVERIFY(ts.read().warnings & kTimeWarningBeforeLastSeen);   // the place moved it an hour; the 3 hours are still asked about
    }

    void aCorrectedPlaceWithNothingSavedStillShiftsTheStamp() {
        for (const bool nearTheBuild : {false, true}) {
            const common::UtcMs windows = nearTheBuild ? common::plusMs(kBuild, 30 * common::kMsPerMinute) : at(2027, 3, 1, 12, 0);
            common::FakeClock clock(windows, 14400);
            MemoryTimeStore store;
            QVERIFY(store.setLastSeen(windows).ok());   // Windows' zone and Dubai's agree: the time shown so far
            TimeSource ts(clock, zone("Asia/Dubai"), kBuild, store);
            ts.setZone(zone("Asia/Karachi"));
            QCOMPARE(store.lastSeen()->ms, nearTheBuild ? kBuild.ms : windows.ms - common::kMsPerHour);   // never below the build
        }
    }

    // ---- Item 70: the countdown under a zone warning ------------------------------------------------------------------------------------

    void aPhoneTimeUnderAZoneWarningCountsDown() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 10800);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 13, 0)).id).ok());
        clock.setOsOffsetSeconds(14400);
        const TimeReading r = ts.read();
        QVERIFY(trustOf(r.warnings) == TimeTrust::Zone);
        QVERIFY(r.tied);
        QVERIFY(countsDown(trustOf(r.warnings), r.tied));
        static_assert(countsDown(TimeTrust::Trusted, false) && countsDown(TimeTrust::Zone, true) && !countsDown(TimeTrust::Zone, false) &&
                          !countsDown(TimeTrust::Doubt, true) && !countsDown(TimeTrust::Unset, true),
                      "the table of item 70");
    }

    void aPlainWallUnderAZoneWarningDoesNot() {
        common::FakeClock clock(at(2027, 3, 1, 12, 0), 14400);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.acknowledgeClock().ok());
        const TimeReading r = ts.read();
        QVERIFY(trustOf(r.warnings) == TimeTrust::Zone);
        QVERIFY(!r.tied);
        QVERIFY(!countsDown(trustOf(r.warnings), r.tied));
    }

    void aPerRunPhoneTimeUnderAZoneWarningDoesNot() {
        common::FakeClock clock(at(2010, 1, 1, 0, 0), 14400);
        MemoryTimeStore store;
        TimeSource ts(clock, zone("Asia/Baghdad"), kBuild, store);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(at(2027, 3, 1, 12, 0)).id).ok());
        const TimeReading r = ts.read();
        QVERIFY(r.lostAtRestart);
        QVERIFY(!r.tied);
        QVERIFY(!countsDown(trustOf(r.warnings), r.tied));
    }

    // ---- the time typed at the wall (1.0.6, lane H) ----

    void aTypedTimeIsHeldThenSavedAsAPhonesTime() {
        EntryPc pc;   // Windows 15:00 in Baghdad
        (void)pc.ts.read();
        const int writes = pc.store.writes;
        const WallEntryAnswer r = pc.ts.beginWallEntry(typed(2027, 3, 15, 16, 35));
        QVERIFY(r.ok());
        QVERIFY(!r.entry.olderThanLastSeen);
        QVERIFY(!r.entry.thisRunOnly);
        QVERIFY(!r.entry.twice);
        QCOMPARE(pc.store.writes, writes);                       // read back first: nothing is saved
        QCOMPARE(pc.ts.read().wall.date.d, 1);
        pc.clock.advanceMs(90 * common::kMsPerSecond);           // it runs on while he reads
        QVERIFY(pc.ts.wallEntry().has_value());
        QCOMPARE(pc.ts.wallEntry()->wall.minute, 36);
        QCOMPARE(pc.ts.wallEntry()->wall.second, 30);
        QVERIFY(pc.ts.setTimeAtWall(r.entry.id).ok());
        const TimeReading now = pc.ts.read();
        QCOMPARE(now.utc.ms, at(2027, 3, 15, 13, 36, 30).ms);
        QVERIFY(trustOf(now.warnings) == TimeTrust::Trusted);
        QVERIFY(now.tied);
        QCOMPARE(pc.store.lastSeen()->ms, now.utc.ms);
        QVERIFY(!pc.ts.wallEntry().has_value());
        QCOMPARE(codeOf(pc.ts.setTimeAtWall(r.entry.id)), std::string("time.no_pending_proposal"));   // once
        pc.store.reload();
        QCOMPARE(pc.ts.read().utc.ms, now.utc.ms);
    }

    void aTypedTimeThatCannotBeRightIsRefusedAndChangesNothing() {
        struct Case { common::CivilDateTime t; WallRefusal why; };
        const Case cases[] = {{typed(2027, 2, 31, 10, 0), WallRefusal::Invalid},  {typed(2027, 13, 1, 10, 0), WallRefusal::Invalid},
                              {typed(2027, 3, 0, 10, 0), WallRefusal::Invalid},   {typed(2027, 3, 1, 24, 0), WallRefusal::Invalid},
                              {typed(2027, 3, 1, 10, 60), WallRefusal::Invalid},  {typed(2027, 2, 29, 10, 0), WallRefusal::Invalid},
                              {typed(2026, 12, 1, 2, 59), WallRefusal::BeforeBuild}, {typed(2010, 1, 1, 0, 0), WallRefusal::BeforeBuild},
                              {typed(2800, 1, 1, 0, 0), WallRefusal::OutOfRange}};
        for (const Case& c : cases) {
            EntryPc pc;
            (void)pc.ts.read();
            const std::int64_t before = pc.ts.read().utc.ms;
            const int writes = pc.store.writes;
            const std::uint64_t old = pc.hold(typed(2027, 3, 2, 10, 0));
            QVERIFY(old != 0);
            QVERIFY(pc.ts.beginWallEntry(c.t).refusal == c.why);
            QVERIFY(!pc.ts.wallEntry().has_value());                                       // and the one before it is not left behind to be saved
            QCOMPARE(codeOf(pc.ts.setTimeAtWall(old)), std::string("time.no_pending_proposal"));
            QCOMPARE(pc.store.writes, writes);
            QCOMPARE(pc.ts.read().utc.ms, before);
        }
        EntryPc pc;
        QVERIFY(pc.ts.beginWallEntry(typed(2026, 12, 1, 3, 0)).ok());   // the build itself, in Baghdad
        QVERIFY(pc.ts.beginWallEntry(typed(2028, 2, 29, 0, 0)).ok());
    }

    void anHourTheClocksJumpOverIsRefused() {
        EntryPc pc(at(2027, 3, 1, 12, 0), "America/New_York", -18000);   // 14 March 2027: 02:00 becomes 03:00
        QVERIFY(pc.ts.beginWallEntry(typed(2027, 3, 14, 2, 30)).refusal == WallRefusal::NoSuchTime);
        QVERIFY(!pc.ts.wallEntry().has_value());
        QVERIFY(pc.ts.beginWallEntry(typed(2027, 3, 14, 1, 59)).ok());
        QVERIFY(pc.ts.beginWallEntry(typed(2027, 3, 14, 3, 0)).ok());
    }

    void anHourTheClockShowsTwiceFollowsWindowsOnlyWhenWindowsIsBelievable() {
        // 7 November 2027, New York: 01:30 is 05:30 UTC and again 06:30 UTC
        struct Case { common::UtcMs windows; int offset; common::UtcMs taken; };
        const Case cases[] = {{at(2027, 11, 7, 5, 0), -14400, at(2027, 11, 7, 5, 30)},
                              {at(2027, 11, 7, 6, 50), -18000, at(2027, 11, 7, 6, 30)},
                              {at(2010, 1, 1, 0, 0), -18000, at(2027, 11, 7, 5, 30)}};   // a dead battery's winter says nothing about tonight
        for (const Case& c : cases) {
            EntryPc pc(c.windows, "America/New_York", c.offset);
            const WallEntryAnswer r = pc.ts.beginWallEntry(typed(2027, 11, 7, 1, 30));
            QVERIFY(r.ok());
            QVERIFY(r.entry.twice);
            QVERIFY(pc.ts.setTimeAtWall(r.entry.id).ok());
            QCOMPARE(pc.ts.read().utc.ms, c.taken.ms);
        }
    }

    void aTypedTimeBeforeTheLastSeenIsSaidAndMayBeSaved() {
        EntryPc pc;
        (void)pc.ts.read();   // the stamp: 15:00
        const WallEntryAnswer ten = pc.ts.beginWallEntry(typed(2027, 3, 1, 14, 50));
        QVERIFY(ten.ok());
        QVERIFY(!ten.entry.olderThanLastSeen);   // ten minutes: not yet
        const WallEntryAnswer r = pc.ts.beginWallEntry(typed(2027, 3, 1, 14, 49));
        QVERIFY(r.ok());
        QVERIFY(r.entry.olderThanLastSeen);
        QVERIFY(pc.ts.wallEntry()->olderThanLastSeen);
        QVERIFY(pc.ts.setTimeAtWall(r.entry.id).ok());
        QVERIFY(trustOf(pc.ts.read().warnings) == TimeTrust::Trusted);   // the stamp went back with it
        QCOMPARE(pc.ts.read().wall.minute, 49);
    }

    void aTypedTimeUnderADeadBatteryHoldsForThisRunOnly() {
        EntryPc pc(at(2010, 1, 1, 0, 5));
        QVERIFY(trustOf(pc.ts.read().warnings) == TimeTrust::Unset);
        const WallEntryAnswer r = pc.ts.beginWallEntry(typed(2027, 3, 15, 16, 35));
        QVERIFY(r.ok());
        QVERIFY(r.entry.thisRunOnly);
        QVERIFY(pc.ts.setTimeAtWall(r.entry.id).ok());
        QVERIFY(trustOf(pc.ts.read().warnings) == TimeTrust::Trusted);
        QVERIFY(pc.ts.read().lostAtRestart);
        QVERIFY(pc.store.saved().perRun);
        pc.store.reload();
        QVERIFY(trustOf(pc.ts.read().warnings) == TimeTrust::Unset);   // asked for again
        pc.clock.setUtc(at(2027, 3, 16, 5, 0));
        QVERIFY(trustOf(pc.ts.read().warnings) == TimeTrust::Doubt);
    }

    void aFailedSaveOfATypedTimeChangesNothing() {
        EntryPc pc;
        (void)pc.ts.read();
        const std::uint64_t phone = pc.ts.proposeFromPhone(at(2027, 3, 1, 14, 0)).id;
        const std::uint64_t id = pc.hold(typed(2027, 3, 15, 16, 35));
        pc.store.failWrites = true;
        QCOMPARE(codeOf(pc.ts.setTimeAtWall(id)), std::string("store.write_failed"));
        QCOMPARE(pc.ts.read().wall.date.d, 1);
        QVERIFY(pc.ts.hasPendingProposal());
        QVERIFY(phone != 0);
        pc.store.failWrites = false;
        QVERIFY(pc.ts.setTimeAtWall(id).ok());   // the entry was still held
        QCOMPARE(pc.ts.read().wall.date.d, 15);
    }

    void anEntryIsVoidWhenSomethingMayHaveMadeItWrong() {
        enum class What { TooOld, SleepByTicks, SleepByEvent, WindowsForward, WindowsBack, Zone, Phone, Acknowledged, WindowsTime, Cancelled, Another };
        for (const What w : {What::TooOld, What::SleepByTicks, What::SleepByEvent, What::WindowsForward, What::WindowsBack, What::Zone, What::Phone,
                             What::Acknowledged, What::WindowsTime, What::Cancelled, What::Another}) {
            EntryPc pc;
            (void)pc.ts.read();
            const std::uint64_t id = pc.hold(typed(2027, 3, 15, 16, 35));
            QVERIFY(id != 0);
            pc.clock.advanceMs(TimeSource::kWallEntryLifetimeMs);
            QVERIFY(pc.ts.wallEntry().has_value());   // the last moment it holds
            switch (w) {
                case What::TooOld: pc.clock.advanceMs(1); break;
                case What::SleepByTicks: pc.clock.sleepMs(TimeSource::kWallEntrySleepMs, false, true); break;
                case What::SleepByEvent: pc.ts.powerEvent(TimeSource::PowerEvent::Suspend); break;
                case What::WindowsForward: pc.clock.setUtc(common::plusMs(pc.clock.nowUtc(), TimeSource::kIgnoreBelowMs)); break;
                case What::WindowsBack: pc.clock.setUtc(common::plusMs(pc.clock.nowUtc(), -TimeSource::kIgnoreBelowMs)); break;
                case What::Zone: pc.ts.setZone(zone("Asia/Tehran")); break;
                case What::Phone: QVERIFY(pc.ts.confirmProposal(pc.ts.proposeFromPhone(at(2027, 3, 1, 14, 0)).id).ok()); break;
                case What::Acknowledged: QVERIFY(pc.ts.acknowledgeClock().ok()); break;
                case What::WindowsTime: QVERIFY(pc.ts.useWindowsTime().ok()); break;
                case What::Cancelled: pc.ts.cancelWallEntry(); break;
                case What::Another: QVERIFY(pc.hold(typed(2027, 3, 16, 9, 0)) != id); break;
            }
            const std::int64_t before = pc.ts.read().utc.ms;
            const int writes = pc.store.writes;
            QCOMPARE(pc.ts.wallEntry().has_value(), w == What::Another);
            QCOMPARE(codeOf(pc.ts.setTimeAtWall(id)), std::string("time.no_pending_proposal"));
            QCOMPARE(pc.ts.read().utc.ms, before);
            QCOMPARE(pc.store.writes, writes);
        }
    }

    void aWindowsClockSetAndSetBackStillVoidsTheEntry() {
        EntryPc pc;
        (void)pc.ts.read();
        const std::uint64_t id = pc.hold(typed(2027, 3, 15, 16, 35));
        pc.clock.setUtc(at(2027, 5, 1, 0, 0));
        (void)pc.ts.read();   // seen by the wall's own reading
        pc.clock.setUtc(at(2027, 3, 1, 12, 0));
        (void)pc.ts.read();
        QVERIFY(!pc.ts.wallEntry().has_value());
        QCOMPARE(codeOf(pc.ts.setTimeAtWall(id)), std::string("time.no_pending_proposal"));
    }

    void onlyOneOfATypedTimeAndAPhonesProposalWins() {
        EntryPc pc;
        (void)pc.ts.read();
        const std::uint64_t id = pc.hold(typed(2027, 3, 15, 16, 35));
        const std::uint64_t phone = pc.ts.proposeFromPhone(at(2027, 3, 1, 14, 0)).id;
        QVERIFY(phone != 0);
        QVERIFY(pc.ts.wallEntry().has_value());        // a proposal alone changes nothing
        QVERIFY(pc.ts.setTimeAtWall(id).ok());
        QVERIFY(!pc.ts.hasPendingProposal());
        QCOMPARE(codeOf(pc.ts.confirmProposal(phone)), std::string("time.no_pending_proposal"));
        QCOMPARE(pc.ts.read().wall.date.d, 15);
        // declined at the wall: the entry he was typing is still good
        EntryPc other;
        (void)other.ts.read();
        const std::uint64_t kept = other.hold(typed(2027, 3, 15, 16, 35));
        QVERIFY(other.ts.proposeFromPhone(at(2027, 3, 1, 14, 0)).id != 0);
        other.ts.discardProposal();
        QVERIFY(other.ts.setTimeAtWall(kept).ok());
    }

    void aTypedTimeIsKeptUnderAWrongWindowsZone() {
        EntryPc pc(at(2027, 3, 1, 12, 0), "Asia/Baghdad", 0);   // Windows is on London's zone
        const std::uint64_t id = pc.hold(typed(2027, 3, 1, 15, 0));
        QVERIFY(pc.ts.setTimeAtWall(id).ok());
        QCOMPARE(pc.ts.read().utc.ms, at(2027, 3, 1, 12, 0).ms);
        QVERIFY(trustOf(pc.ts.read().warnings) == TimeTrust::Zone);
    }

    // ---- a time typed at the wall is a wall hour: the place corrected afterwards leaves it as he read it ----

    void aTypedHourStaysWhenThePlaceIsCorrected() {
        // Windows wrong by two hours, or right to the minute; on the zone of the mosque's real place, or on the wrong one's
        for (const int windowsHour : {7, 9})
            for (const int offset : {10800, 14400}) {
                EntryPc pc(at(2027, 3, 1, windowsHour, 0), "Asia/Riyadh", offset);
                pc.type(typed(2027, 3, 1, 13, 0));
                for (int again = 0; again < 2; ++again) {
                    pc.ts.setZone(zone("Asia/Dubai"));
                    const TimeReading r = pc.ts.read();
                    QCOMPARE(r.utc.ms, at(2027, 3, 1, 9, 0).ms);
                    pc.checkWall(typed(2027, 3, 1, 13, 0));
                    QVERIFY(r.question == TimeQuestion::None);
                    QVERIFY(trustOf(r.warnings) == (offset == 14400 ? TimeTrust::Trusted : TimeTrust::Zone));
                    const SavedTime kept = pc.store.saved();   // what an older app adds to Windows' wall fields
                    QCOMPARE(kept.correctionMs, kept.tiedMs.value_or(0) - kept.zoneDiffMs.value_or(0));
                    pc.ts.setZone(zone("Asia/Riyadh"));
                    QCOMPARE(pc.ts.read().utc.ms, at(2027, 3, 1, 10, 0).ms);
                    pc.checkWall(typed(2027, 3, 1, 13, 0));
                    QVERIFY(pc.ts.read().question == TimeQuestion::None);
                }
            }
    }

    void aTypedHourStaysThroughTwoCorrectionsInARow() {
        EntryPc pc(at(2027, 3, 1, 7, 0), "Asia/Riyadh", 10800);
        pc.type(typed(2027, 3, 1, 13, 0));
        pc.ts.setZone(zone("Asia/Dubai"));   // no reading in between
        pc.ts.setZone(zone("Asia/Karachi"));
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        QCOMPARE(pc.ts.read().utc.ms, at(2027, 3, 1, 8, 0).ms);
        QVERIFY(pc.ts.read().question == TimeQuestion::None);
    }

    void aTypedHourStaysWhenThePlaceIsCorrectedAfterARestart() {
        EntryPc pc(at(2027, 3, 1, 7, 0), "Asia/Riyadh", 10800);
        pc.type(typed(2027, 3, 1, 13, 0));
        pc.store.reload();
        TimeSource next(pc.clock, zone("Asia/Riyadh"), kBuild, pc.store);
        QCOMPARE(next.read().wall.hour, 13);
        next.setZone(zone("Asia/Dubai"));
        QCOMPARE(next.read().wall.hour, 13);
        pc.store.reload();
        TimeSource third(pc.clock, zone("Asia/Dubai"), kBuild, pc.store);
        QCOMPARE(third.read().wall.hour, 13);
        QCOMPARE(third.read().utc.ms, at(2027, 3, 1, 9, 0).ms);
        QVERIFY(third.read().question == TimeQuestion::None);
    }

    void aTypedHourStaysAcrossSummerTime() {
        // Cairo is +3 in summer as Riyadh, +2 in winter; the hour of the day of the correction decides, whenever Windows' date is
        for (const bool summer : {false, true}) {
            EntryPc pc(at(2027, summer ? 7 : 1, 15, 7, 0), "Asia/Riyadh", 10800);
            const common::CivilDateTime t = typed(2027, summer ? 7 : 1, 15, 13, 0);
            pc.type(t);
            pc.ts.setZone(zone("Africa/Cairo"));
            pc.checkWall(t);
            QCOMPARE(pc.ts.read().utc.ms, at(2027, summer ? 7 : 1, 15, summer ? 10 : 11, 0).ms);
            QVERIFY(pc.ts.read().question == TimeQuestion::None);
            pc.ts.setZone(zone("Asia/Riyadh"));
            pc.checkWall(t);
        }
    }

    void theStampFollowsATypedHour() {
        // to the east the instant goes back by hours, farther than the stamp's tolerance: the right time must not look earlier than one already shown
        EntryPc pc(at(2027, 3, 1, 7, 0), "Asia/Riyadh", 10800);
        pc.type(typed(2027, 3, 1, 13, 0));
        pc.ts.setZone(zone("Asia/Karachi"));
        QVERIFY((pc.ts.read().warnings & kTimeWarningBeforeLastSeen) == 0);
        QCOMPARE(pc.store.lastSeen()->ms, at(2027, 3, 1, 8, 0).ms);
        pc.ts.setZone(zone("Asia/Riyadh"));   // to the west: the instant goes forward, the stamp only by an ordinary reading
        QVERIFY((pc.ts.read().warnings & kTimeWarningBeforeLastSeen) == 0);
        // never below the build
        EntryPc young(at(2026, 12, 1, 1, 0), "Asia/Riyadh", 10800);
        young.type(typed(2026, 12, 1, 3, 30));
        young.ts.setZone(zone("Asia/Dubai"));
        QCOMPARE(young.store.lastSeen()->ms, kBuild.ms);
    }

    void aTypedTimeOfThisRunStaysToo() {
        EntryPc pc(at(2010, 1, 1, 0, 0), "Asia/Riyadh", 10800);   // a dead battery
        pc.type(typed(2027, 3, 1, 13, 0));
        QVERIFY(pc.ts.read().lostAtRestart);
        pc.ts.setZone(zone("Asia/Dubai"));
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        QCOMPARE(pc.ts.read().utc.ms, at(2027, 3, 1, 9, 0).ms);
        QVERIFY(pc.ts.read().question == TimeQuestion::None);
        QVERIFY(pc.ts.read().lostAtRestart);
        const SavedTime s = pc.store.saved();
        QVERIFY(s.perRun && !s.askNextStart);   // ruling 633: no mark
        QCOMPARE(s.correctionMs, s.tiedMs.value_or(0) - s.zoneDiffMs.value_or(0));
        pc.clock.advanceMs(3600000);
        pc.checkWall(typed(2027, 3, 1, 14, 0));
        pc.store.reload();   // dropped with the question, as before
        QVERIFY(pc.store.saved().unconfirmed && !pc.store.saved().tiedMs);
    }

    void aTypedTimeInDoubtStaysInDoubtWithItsHour() {
        EntryPc pc(at(2027, 2, 1, 12, 0), "Asia/Riyadh", 10800);
        pc.type(typed(2027, 3, 1, 13, 0));
        pc.store.reload();   // days off: asked at every start
        QVERIFY(pc.ts.read().question == TimeQuestion::Confirm);
        pc.ts.setZone(zone("Asia/Dubai"));
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        QVERIFY(pc.ts.read().question == TimeQuestion::Confirm);
        QVERIFY(pc.ts.acknowledgeClock().ok());   // «نعم» is a reading of the wall's face too: the hour is still a wall hour
        QVERIFY(pc.ts.read().question == TimeQuestion::None);
        pc.ts.setZone(zone("Asia/Riyadh"));
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        QVERIFY(pc.ts.read().question == TimeQuestion::None);
    }

    void aTypedTimeBeforeTheBuildIsAskedAboutOnceWindowsIsRight() {
        // Windows' battery died after the confirmation: the rules of that other year say nothing certain about the typed hour
        EntryPc pc(at(2027, 7, 1, 7, 0), "Asia/Riyadh", 10800);
        pc.type(typed(2027, 7, 1, 13, 0));
        pc.store.reload();
        common::FakeClock clock(at(2010, 7, 1, 0, 0), 10800);
        TimeSource next(clock, zone("Asia/Riyadh"), kBuild, pc.store);
        QVERIFY(next.read().question == TimeQuestion::BeforeBuild);
        next.setZone(zone("Asia/Tehran"));   // summer time in 2010, none in 2027
        QVERIFY(next.read().question == TimeQuestion::BeforeBuild);
        clock.setUtc(at(2027, 7, 1, 8, 0));
        QVERIFY(next.read().question == TimeQuestion::Confirm);
    }

    void aTypedHourThatTheNewPlaceSkipsOrRepeatsIsAskedAbout() {
        struct Case { common::CivilDateTime t; int wallHour; };
        // Cairo 2027: 00:00 to 01:00 on 30 April does not exist, 23:00 to 24:00 on 28 October comes twice
        for (const Case& c : {Case{typed(2027, 4, 30, 0, 30), 1}, Case{typed(2027, 10, 28, 23, 30), 23}}) {
            EntryPc pc(at(2027, c.t.date.m, c.t.date.d, 12, 0), "Asia/Riyadh", 10800);
            pc.type(c.t);
            pc.ts.setZone(zone("Africa/Cairo"));
            const TimeReading r = pc.ts.read();
            QVERIFY(r.question == TimeQuestion::Confirm);
            QCOMPARE(r.wall.hour, c.wallHour);
            QCOMPARE(r.wall.minute, 30);
            QVERIFY(pc.ts.acknowledgeClock().ok());
            QVERIFY(pc.ts.read().question == TimeQuestion::None);
        }
    }

    void aSetClockUnderATypedHourChangesNothingOfThis() {
        EntryPc pc(at(2027, 3, 1, 7, 0), "Asia/Riyadh", 10800);
        pc.type(typed(2027, 3, 1, 13, 0));
        pc.clock.setUtc(at(2027, 3, 1, 9, 0));   // somebody sets Windows: absorbed
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        pc.clock.setOsOffsetSeconds(14400);
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        pc.ts.setZone(zone("Asia/Dubai"));
        pc.checkWall(typed(2027, 3, 1, 13, 0));
        QVERIFY(pc.ts.read().question == TimeQuestion::None);
    }

    void aPhonesOrWindowsTimeIsNoTypedHour() {
        enum class By { Phone, PhoneAgrees, Windows, PhoneOnly };
        for (const By by : {By::Phone, By::PhoneAgrees, By::Windows, By::PhoneOnly}) {
            EntryPc pc(at(2027, 2, 1, 7, 0), "Asia/Riyadh", 10800);
            if (by != By::PhoneOnly) pc.type(typed(2027, 3, 1, 13, 0));
            common::UtcMs right = at(2027, 3, 1, 10, 0);
            if (by == By::PhoneAgrees) pc.store.reload();   // in Doubt, where agreement is asked about
            if (by == By::Phone) right = at(2027, 3, 1, 11, 0);
            if (by == By::Windows) {
                right = pc.clock.nowUtc();
                QVERIFY(pc.ts.useWindowsTime().ok());
            } else {
                const TimeProposal p = pc.ts.proposeFromPhone(right);
                QCOMPARE(p.ackOnly, by == By::PhoneAgrees);
                QVERIFY(pc.ts.confirmProposal(p.id).ok());
            }
            QCOMPARE(pc.ts.read().utc.ms, right.ms);
            pc.ts.setZone(zone("Asia/Dubai"));
            // a phone's time is an instant: the wall's hour moves with the place. A plain wall shows Windows' own fields.
            QCOMPARE(pc.ts.read().utc.ms, by == By::Windows ? right.ms - 3600000 : right.ms);
            QVERIFY(pc.ts.read().question == TimeQuestion::None);
        }
    }

    // The time tab was seen while the clock was not set (it sends a man to Windows' clock), the time was typed at the wall instead, and Windows is repaired
    // later: one question, by either answer, and no other after it (B2).
    void windowsRepairedAfterATypedTimeAsksOnce() {
        for (const bool windowsTime : {false, true}) {
            EntryPc pc(at(2010, 1, 1, 0, 0), "Asia/Riyadh", 10800);
            (void)pc.ts.read();
            pc.ts.expectManualSet();
            pc.type(typed(2027, 3, 1, 13, 0));
            pc.ts.expectManualSet();   // the tab is still open: it is not Unset any more
            QVERIFY(pc.ts.read().question == TimeQuestion::None);
            pc.clock.setUtc(at(2027, 3, 1, 10, 2));
            pc.checkWall(typed(2027, 3, 1, 13, 2));
            QVERIFY(pc.ts.read().question == TimeQuestion::Confirm);
            QVERIFY((windowsTime ? pc.ts.useWindowsTime() : pc.ts.acknowledgeClock()).ok());
            for (int hour = 0; hour < 3; ++hour) {
                QVERIFY(pc.ts.read().question == TimeQuestion::None);
                pc.clock.advanceMs(3600000);
            }
            pc.store.reload();
            QVERIFY(pc.ts.read().question == TimeQuestion::None);
        }
    }

    void aTypedHourReplacesAPhonesTime() {
        EntryPc pc(at(2027, 3, 1, 7, 0), "Asia/Riyadh", 10800);
        QVERIFY(pc.ts.confirmProposal(pc.ts.proposeFromPhone(at(2027, 3, 1, 11, 0)).id).ok());
        pc.type(typed(2027, 3, 1, 13, 0));
        pc.ts.setZone(zone("Asia/Dubai"));
        pc.checkWall(typed(2027, 3, 1, 13, 0));
    }
};

QTEST_APPLESS_MAIN(TestTimeSource)
#include "test_time_source.moc"
