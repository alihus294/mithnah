// Zero-difference check of core/time against tests/golden/tz-offsets.json (76 zones, Node Intl / ICU 78.3 / tzdata 2026e),
// the C++ counterpart of tests/data/test_tz_golden.py. For every zone:
//   * every sample: offset seconds, "+HH:MM" text and local wall fields;
//   * the transition list, rebuilt twice: with the generator's scan (every 2 h, bisect to the second) over offsetSecondsAt, and
//     straight from Zone::transitionsBetween;
//   * wall -> UTC around every transition: the gap is shifted forward, the overlap gives the first occurrence (and the second);
//   * a footer-only pass from 2026-03-10: the POSIX rule alone must reproduce the golden data, except Africa/Casablanca whose
//     rules cannot be written as a footer.
// Timestamps are parsed by hand into UTC fields: no QDateTime, no local time.
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdint>
#include <functional>
#include <set>
#include <vector>

#include "common/civil_date.h"
#include "time/zone.h"

using namespace mithnah;
using namespace mithnah::time;

namespace {

const QString kTzDir = QStringLiteral(MITHNAH_CONTENT_DIR "/tz");

// "YYYY-MM-DDTHH:MM:SS" with optional ".mmmZ"; strict.
bool parseFields(const QString& s, common::CivilDateTime* out) {
    if (s.size() < 19 || s[4] != QLatin1Char('-') || s[7] != QLatin1Char('-') || s[10] != QLatin1Char('T') || s[13] != QLatin1Char(':') ||
        s[16] != QLatin1Char(':'))
        return false;
    bool ok[6];
    out->date.y = s.mid(0, 4).toInt(&ok[0]);
    out->date.m = s.mid(5, 2).toInt(&ok[1]);
    out->date.d = s.mid(8, 2).toInt(&ok[2]);
    out->hour = s.mid(11, 2).toInt(&ok[3]);
    out->minute = s.mid(14, 2).toInt(&ok[4]);
    out->second = s.mid(17, 2).toInt(&ok[5]);
    out->millisecond = 0;
    if (s.size() > 19) {
        if (s.size() != 24 || s[19] != QLatin1Char('.') || s[23] != QLatin1Char('Z')) return false;
        bool okMs = false;
        out->millisecond = s.mid(20, 3).toInt(&okMs);
        if (!okMs) return false;
    }
    for (bool b : ok)
        if (!b) return false;
    return common::isValid(*out);
}

std::int64_t utcSeconds(const QString& iso) {
    common::CivilDateTime f;
    if (!parseFields(iso, &f)) qFatal("bad timestamp in fixture: %s", qPrintable(iso));
    return common::floorDiv(common::utcMsFromUtcFields(f).ms, common::kMsPerSecond);
}

QString fmtLocal(const common::CivilDateTime& f) {
    return QString::asprintf("%04d-%02d-%02dT%02d:%02d:%02d", f.date.y, f.date.m, f.date.d, f.hour, f.minute, f.second);
}

QString fmtOffset(int off) {
    const int a = off < 0 ? -off : off;
    QString s = QString::asprintf("%c%02d:%02d", off >= 0 ? '+' : '-', a / 3600, a % 3600 / 60);
    if (a % 60) s += QString::asprintf(":%02d", a % 60);
    return s;
}

common::CivilDateTime wallOf(std::int64_t utcSec, int off) { return common::utcFieldsFromUtcMs(common::UtcMs{(utcSec + off) * 1000}); }

const std::int64_t kStart = 1767225600;  // 2026-01-01T00:00:00Z
const std::int64_t kEnd = 1924992000;    // 2031-01-01T00:00:00Z

std::vector<OffsetTransition> scan(const std::function<int(std::int64_t)>& f) {
    std::vector<OffsetTransition> out;
    std::int64_t prevT = kStart;
    int prev = f(kStart);
    for (std::int64_t t = kStart + 7200; t <= kEnd; prevT = t, t += 7200) {
        const int cur = f(t);
        if (cur == prev) continue;
        std::int64_t lo = prevT, hi = t;
        while (hi - lo > 1) {
            const std::int64_t mid = lo + (hi - lo) / 2;
            if (f(mid) == prev) lo = mid;
            else hi = mid;
        }
        if (hi < kEnd) out.push_back(OffsetTransition{hi, prev, cur});
        prev = cur;
    }
    return out;
}

}  // namespace

class TestTzGolden : public QObject {
    Q_OBJECT
private:
    QJsonArray zones_;

    // Compares one zone; returns the differences. `force`: instants >= force use the footer alone.
    QStringList compareZone(const QJsonObject& z, std::int64_t force, int* samplesChecked) {
        QStringList diffs;
        const QString name = z.value(QStringLiteral("zone")).toString();
        const common::Result<Zone> loaded = loadZone(kTzDir, name);
        if (!loaded.ok()) return {name + QStringLiteral(": load failed ") + QString::fromStdString(loaded.error().code)};
        const Zone& zone = loaded.value();
        const std::function<int(std::int64_t)> f = [&](std::int64_t t) {
            return t >= force ? zone.data().footer.offsetAt(t) : zone.offsetSecondsAtSeconds(t);
        };

        QJsonArray samples = z.value(QStringLiteral("samples")).toArray();
        const QJsonArray trs = z.value(QStringLiteral("transitions")).toArray();
        for (const QJsonValue& tr : trs)
            for (const QJsonValue& s : tr.toObject().value(QStringLiteral("samples")).toArray()) samples.append(s);
        for (const QJsonValue& sv : samples) {
            const QJsonObject s = sv.toObject();
            const std::int64_t t = utcSeconds(s.value(QStringLiteral("utc")).toString());
            const int off = f(t);
            const QString local = fmtLocal(wallOf(t, off));
            ++*samplesChecked;
            if (off != s.value(QStringLiteral("offsetSeconds")).toInt() || fmtOffset(off) != s.value(QStringLiteral("offset")).toString() ||
                local != s.value(QStringLiteral("local")).toString())
                diffs << QStringLiteral("%1 %2: reader %3 %4, golden %5 %6")
                             .arg(name, s.value(QStringLiteral("utc")).toString())
                             .arg(off)
                             .arg(local)
                             .arg(s.value(QStringLiteral("offsetSeconds")).toInt())
                             .arg(s.value(QStringLiteral("local")).toString());
        }

        std::vector<OffsetTransition> want;
        for (const QJsonValue& tv : trs) {
            const QJsonObject t = tv.toObject();
            want.push_back(OffsetTransition{utcSeconds(t.value(QStringLiteral("utc")).toString()), t.value(QStringLiteral("offsetBeforeSeconds")).toInt(),
                                            t.value(QStringLiteral("offsetAfterSeconds")).toInt()});
        }
        if (int(want.size()) != z.value(QStringLiteral("transitionCount")).toInt()) diffs << name + QStringLiteral(": transitionCount inconsistent");
        if (scan(f) != want) diffs << name + QStringLiteral(": scanned transition list differs");
        if (force == INT64_MAX) {
            if (zone.transitionsBetween(kStart, kEnd) != want) diffs << name + QStringLiteral(": transitionsBetween differs from golden");
            // wall -> UTC at every golden transition
            for (const OffsetTransition& t : want) {
                const int b = t.before, a = t.after;
                auto check = [&](std::int64_t localSec, WallKind kind, std::int64_t utc1, std::int64_t utc2) {
                    const common::CivilDateTime w = common::utcFieldsFromUtcMs(common::UtcMs{localSec * 1000});
                    const common::Result<WallMapping> m = zone.fromWall(w);
                    if (!m.ok() || m.value().kind != kind || m.value().utc.ms != utc1 * 1000 || m.value().secondUtc.ms != utc2 * 1000)
                        diffs << QStringLiteral("%1: fromWall(%2) wrong around transition %3").arg(name, fmtLocal(w)).arg(t.utcSeconds);
                };
                const std::int64_t T = t.utcSeconds;
                check(T + b - 1, a < b ? WallKind::Overlap : WallKind::Unique, T - 1, a < b ? T - 1 + (b - a) : T - 1);
                if (a > b) {  // gap [T+b, T+a): shift forward
                    check(T + b, WallKind::Gap, T, T);
                    check(T + b + (a - b) / 2, WallKind::Gap, T + (a - b) / 2, T + (a - b) / 2);
                    check(T + a - 1, WallKind::Gap, T + (a - b) - 1, T + (a - b) - 1);
                    check(T + a, WallKind::Unique, T, T);
                } else {  // overlap [T+a, T+b): first occurrence before T, second after
                    check(T + a, WallKind::Overlap, T - (b - a), T);
                    check(T + b, WallKind::Unique, T + (b - a), T + (b - a));
                    check(T + a - 1, WallKind::Unique, T - (b - a) - 1, T - (b - a) - 1);
                }
            }
        }
        return diffs;
    }

private slots:
    void initTestCase() {
        QFile f(QStringLiteral(MITHNAH_GOLDEN_DIR "/tz-offsets.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("schema")).toString(), QStringLiteral("mithnah-golden-tz/1"));
        QCOMPARE(root.value(QStringLiteral("tzdata")).toString(), QStringLiteral("2026e"));
        zones_ = root.value(QStringLiteral("zones")).toArray();
        QCOMPARE(root.value(QStringLiteral("zoneCount")).toInt(), 76);
        QCOMPARE(zones_.size(), 76);
    }

    void allZonesZeroDiff() {
        QStringList diffs;
        int samples = 0, transitions = 0;
        for (const QJsonValue& z : zones_) {
            diffs << compareZone(z.toObject(), INT64_MAX, &samples);
            transitions += z.toObject().value(QStringLiteral("transitionCount")).toInt();
        }
        qInfo("tz golden: zones=%d samples=%d transitions=%d diffs=%d", zones_.size(), samples, transitions, diffs.size());
        QVERIFY2(diffs.isEmpty(), qPrintable(diffs.mid(0, 20).join(QLatin1Char('\n'))));
        QVERIFY(samples > 1000);
        QVERIFY(transitions > 100);
    }

    void footerAloneMatchesGolden() {
        const std::int64_t force = 1773100800;  // 2026-03-10T00:00:00Z, after America/Vancouver's last table transition
        std::set<QString> differing;
        int samples = 0;
        for (const QJsonValue& z : zones_)
            if (!compareZone(z.toObject(), force, &samples).isEmpty()) differing.insert(z.toObject().value(QStringLiteral("zone")).toString());
        QStringList d(differing.begin(), differing.end());
        qInfo("footer-only pass: samples=%d differing=[%s]", samples, qPrintable(d.join(QLatin1Char(','))));
        QCOMPARE(d, QStringList{QStringLiteral("Africa/Casablanca")});
    }
};

QTEST_APPLESS_MAIN(TestTzGolden)
#include "tz_test.moc"
