// Zone conversions on the bundled data: wall -> UTC in gaps (shift forward) and overlaps (first occurrence), the footer rule
// after the 2037 table, table/footer agreement, and zone-name safety.
#include <QtTest>

#include <QDirIterator>

#include <cstdint>
#include <set>
#include <string>

#include "common/civil_date.h"
#include "time/zone.h"

using namespace mithnah;
using namespace mithnah::time;

namespace {

const QString kTzDir = QStringLiteral(MITHNAH_CONTENT_DIR "/tz");

common::CivilDateTime fields(int y, int m, int d, int hh, int mi, int ss = 0, int ms = 0) {
    common::CivilDateTime f;
    f.date = common::CivilDate{y, m, d};
    f.hour = hh;
    f.minute = mi;
    f.second = ss;
    f.millisecond = ms;
    return f;
}
std::int64_t utcMs(int y, int m, int d, int hh, int mi, int ss = 0, int ms = 0) {
    return common::utcMsFromUtcFields(fields(y, m, d, hh, mi, ss, ms)).ms;
}
std::int64_t utcSec(int y, int m, int d, int hh, int mi, int ss = 0) { return utcMs(y, m, d, hh, mi, ss) / 1000; }

Zone zone(const char* name) {
    common::Result<Zone> z = loadZone(kTzDir, QLatin1String(name));
    if (!z.ok()) qFatal("load %s: %s", name, z.error().code.c_str());
    return std::move(z).value();
}

WallMapping map(const Zone& z, const common::CivilDateTime& f) {
    const common::Result<WallMapping> r = z.fromWall(f);
    if (!r.ok()) qFatal("fromWall: %s", r.error().code.c_str());
    return r.value();
}

}  // namespace

class TestZone : public QObject {
    Q_OBJECT
private slots:
    void newYorkGapShiftsForward() {
        const Zone ny = zone("America/New_York");
        // 2026-03-08 02:00 EST -> 03:00 EDT. 02:30 does not exist: read with the offset before (-5 h) = 07:30Z, shown as 03:30.
        const WallMapping m = map(ny, fields(2026, 3, 8, 2, 30, 15, 250));
        QCOMPARE(int(m.kind), int(WallKind::Gap));
        QCOMPARE(m.utc.ms, utcMs(2026, 3, 8, 7, 30, 15, 250));
        QCOMPARE(m.offsetSeconds, -14400);
        QCOMPARE(ny.wallAt(m.utc), fields(2026, 3, 8, 3, 30, 15, 250));
        // first missing second and last second before
        QCOMPARE(int(map(ny, fields(2026, 3, 8, 2, 0)).kind), int(WallKind::Gap));
        QCOMPARE(map(ny, fields(2026, 3, 8, 2, 0)).utc.ms, utcMs(2026, 3, 8, 7, 0));
        const WallMapping before = map(ny, fields(2026, 3, 8, 1, 59, 59, 999));
        QCOMPARE(int(before.kind), int(WallKind::Unique));
        QCOMPARE(before.utc.ms, utcMs(2026, 3, 8, 6, 59, 59, 999));
        const WallMapping after = map(ny, fields(2026, 3, 8, 3, 0));
        QCOMPARE(int(after.kind), int(WallKind::Unique));
        QCOMPARE(after.utc.ms, utcMs(2026, 3, 8, 7, 0));
    }

    void newYorkOverlapFirstOccurrence() {
        const Zone ny = zone("America/New_York");
        // 2026-11-01 02:00 EDT -> 01:00 EST: 01:30 happens twice, 05:30Z (EDT) then 06:30Z (EST).
        const WallMapping m = map(ny, fields(2026, 11, 1, 1, 30));
        QCOMPARE(int(m.kind), int(WallKind::Overlap));
        QCOMPARE(m.utc.ms, utcMs(2026, 11, 1, 5, 30));
        QCOMPARE(m.offsetSeconds, -14400);
        QCOMPARE(m.secondUtc.ms, utcMs(2026, 11, 1, 6, 30));
        QCOMPARE(m.secondOffsetSeconds, -18000);
        QCOMPARE(int(map(ny, fields(2026, 11, 1, 1, 0)).kind), int(WallKind::Overlap));
        QCOMPARE(int(map(ny, fields(2026, 11, 1, 0, 59, 59, 999)).kind), int(WallKind::Unique));
        QCOMPARE(int(map(ny, fields(2026, 11, 1, 2, 0)).kind), int(WallKind::Unique));
        QCOMPARE(map(ny, fields(2026, 11, 1, 2, 0)).utc.ms, utcMs(2026, 11, 1, 7, 0));
    }

    void footerGovernsAfterTable() {
        const Zone ny = zone("America/New_York");
        QCOMPARE(ny.offsetSecondsAt(common::UtcMs{utcMs(2040, 7, 1, 12, 0)}), -14400);
        QCOMPARE(ny.offsetSecondsAt(common::UtcMs{utcMs(2040, 1, 15, 12, 0)}), -18000);
        const std::vector<OffsetTransition> t = ny.transitionsBetween(utcSec(2040, 1, 1, 0, 0), utcSec(2041, 1, 1, 0, 0));
        QCOMPARE(int(t.size()), 2);
        QCOMPARE(t[0], (OffsetTransition{utcSec(2040, 3, 11, 7, 0), -18000, -14400}));
        QCOMPARE(t[1], (OffsetTransition{utcSec(2040, 11, 4, 6, 0), -14400, -18000}));
        QCOMPARE(int(map(ny, fields(2040, 3, 11, 2, 30)).kind), int(WallKind::Gap));
        QCOMPARE(int(map(ny, fields(2040, 11, 4, 1, 30)).kind), int(WallKind::Overlap));
        QCOMPARE(int(map(ny, fields(9999, 11, 7, 1, 30)).kind), int(WallKind::Overlap));  // 7 Nov 9999 is the first Sunday
        // Southern hemisphere through the footer (Sydney 2040: ends 31 Mar 16:00Z, starts 6 Oct 16:00Z).
        const Zone syd = zone("Australia/Sydney");
        const std::vector<OffsetTransition> s = syd.transitionsBetween(utcSec(2040, 1, 1, 0, 0), utcSec(2041, 1, 1, 0, 0));
        QCOMPARE(int(s.size()), 2);
        QCOMPARE(s[0], (OffsetTransition{utcSec(2040, 3, 31, 16, 0), 39600, 36000}));
        QCOMPARE(s[1], (OffsetTransition{utcSec(2040, 10, 6, 16, 0), 36000, 39600}));
    }

    void boundaryAtLastTableTransition() {
        // The 2037 table end and the footer agree, so the offset list runs continuously across 2037/2038.
        const Zone ny = zone("America/New_York");
        const std::vector<OffsetTransition> t = ny.transitionsBetween(utcSec(2036, 1, 1, 0, 0), utcSec(2040, 1, 1, 0, 0));
        QCOMPARE(int(t.size()), 8);
        for (std::size_t i = 1; i < t.size(); ++i) QCOMPARE(t[i].before, t[i - 1].after);
    }

    void tableAndFooterAgreeForEveryZone() {
        // For every bundled zone the footer alone must reproduce the table's offsets over 2027-2037 (the years zic made explicit
        // only because of -b fat). Exactly Gaza and Hebron differ: their DST is suspended around Ramadan by an explicit year-by-year
        // table that no POSIX rule can express (the same two zones come out of an independent pass with tests/data/tzif.py
        // sampling every 6 h). Their table is used up to 2037; after that the footer is an approximation, recorded for the director.
        const std::set<QString> cannot = {QStringLiteral("Asia/Gaza"), QStringLiteral("Asia/Hebron")};
        std::set<QString> differing;
        int zones = 0;
        QDirIterator it(kTzDir, QDir::Files, QDirIterator::Subdirectories);
        const std::int64_t lo = utcSec(2027, 1, 1, 0, 0), hi = utcSec(2037, 1, 1, 0, 0);
        while (it.hasNext()) {
            const QString path = it.next();
            if (path.endsWith(QLatin1String("manifest.json"))) continue;
            const QString name = path.mid(kTzDir.size() + 1);
            const Zone z = zone(name.toLatin1().constData());
            ++zones;
            const PosixTz& f = z.data().footer;
            std::vector<OffsetTransition> fromFooter;
            for (const std::int64_t e : f.eventInstants(lo, hi))
                if (f.offsetAt(e - 1) != f.offsetAt(e)) fromFooter.push_back(OffsetTransition{e, f.offsetAt(e - 1), f.offsetAt(e)});
            if (fromFooter != z.transitionsBetween(lo, hi) || f.offsetAt(lo) != z.offsetSecondsAtSeconds(lo)) differing.insert(name);
        }
        QCOMPARE(zones, 359);
        QStringList got(differing.begin(), differing.end());
        QCOMPARE(got, QStringList(cannot.begin(), cannot.end()));
    }

    void fixedZones() {
        const Zone utc = zone("UTC");
        const WallMapping m = map(utc, fields(2026, 6, 1, 12, 0));
        QCOMPARE(int(m.kind), int(WallKind::Unique));
        QCOMPARE(m.utc.ms, utcMs(2026, 6, 1, 12, 0));
        const Zone bgd = zone("Asia/Baghdad");
        QCOMPARE(map(bgd, fields(2026, 12, 12, 0, 30)).utc.ms, utcMs(2026, 12, 11, 21, 30));
        QCOMPARE(bgd.wallAt(common::UtcMs{utcMs(2026, 12, 11, 21, 30)}), fields(2026, 12, 12, 0, 30));
        // extreme instants do not overflow (sanitizer build)
        (void)bgd.wallAt(common::UtcMs{INT64_MAX});
        (void)bgd.wallAt(common::UtcMs{INT64_MIN});
        QCOMPARE(bgd.offsetSecondsAt(common::UtcMs{INT64_MIN}), bgd.data().types[0].utOffset);
        // the extremes of the valid range still map
        QVERIFY(bgd.fromWall(fields(1, 1, 1, 0, 0)).ok());
        QVERIFY(bgd.fromWall(fields(9999, 12, 31, 23, 59, 59, 999)).ok());
    }

    void invalidFieldsRejected() {
        const Zone ny = zone("America/New_York");
        for (const common::CivilDateTime& f : {fields(2026, 2, 30, 0, 0), fields(2026, 1, 1, 24, 0), fields(2026, 1, 1, 0, 60),
                                               fields(2026, 1, 1, 0, 0, 60), fields(2026, 1, 1, 0, 0, 0, 1000), fields(0, 1, 1, 0, 0),
                                               fields(10000, 1, 1, 0, 0)}) {
            const common::Result<WallMapping> r = ny.fromWall(f);
            QVERIFY(!r.ok());
            QCOMPARE(QString::fromStdString(r.error().code), QStringLiteral("zone.invalid_fields"));
        }
    }

    void zoneNames() {
        for (const char* ok : {"Asia/Baghdad", "America/Argentina/Buenos_Aires", "Etc/GMT+3", "Etc/GMT-14", "UTC"})
            QVERIFY2(isSafeZoneName(QLatin1String(ok)), ok);
        for (const char* bad : {"", "/etc/passwd", "../UTC", "Asia/../UTC", "Asia//Baghdad", "Asia/", ".hidden", "Asia/Bagh dad",
                                "Asia\\Baghdad", "C:/x", "-rf", "Asia/.x"})
            QVERIFY2(!isSafeZoneName(QLatin1String(bad)), bad);
        QVERIFY(!isSafeZoneName(QString(65, QLatin1Char('A'))));
        QVERIFY(!isSafeZoneName(QStringLiteral("Asia/بغداد")));
        QCOMPARE(QString::fromStdString(loadZone(kTzDir, QStringLiteral("../tz/UTC")).error().code), QStringLiteral("zone.bad_name"));
        QCOMPARE(QString::fromStdString(loadZone(kTzDir, QStringLiteral("Mars/Olympus")).error().code), QStringLiteral("zone.not_found"));
        QCOMPARE(QString::fromStdString(loadZone(kTzDir, QStringLiteral("Asia")).error().code), QStringLiteral("zone.read_failed"));
    }
};

QTEST_APPLESS_MAIN(TestZone)
#include "test_time_zone.moc"
