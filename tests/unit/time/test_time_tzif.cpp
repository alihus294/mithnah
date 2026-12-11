// TZif reader: every bundled zone parses; a malformed corpus (truncation at every byte, bad magic/version, oversized counts in
// both headers, bad indices/offsets/indicators/footers, trailing data) is rejected with the right code; and a seeded mutation
// fuzz never crashes (run under ASan+UBSan with -DMITHNAH_SANITIZE=ON).
#include <QtTest>

#include <QDirIterator>
#include <QFile>

#include <cstdint>
#include <cstring>
#include <string>

#include "common/civil_date.h"
#include "time/tzif_reader.h"
#include "time/zone.h"

using namespace mithnah;
using namespace mithnah::time;

namespace {

const QString kTzDir = QStringLiteral(MITHNAH_CONTENT_DIR "/tz");

std::string readFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) qFatal("cannot open %s", qPrintable(path));
    const QByteArray b = f.readAll();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}

std::uint32_t rd32(const std::string& s, std::size_t at) {
    return (std::uint32_t(std::uint8_t(s[at])) << 24) | (std::uint32_t(std::uint8_t(s[at + 1])) << 16) |
           (std::uint32_t(std::uint8_t(s[at + 2])) << 8) | std::uint32_t(std::uint8_t(s[at + 3]));
}
void wr32(std::string& s, std::size_t at, std::uint32_t v) {
    s[at] = char(v >> 24);
    s[at + 1] = char(v >> 16);
    s[at + 2] = char(v >> 8);
    s[at + 3] = char(v);
}
void wr64(std::string& s, std::size_t at, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) s[at + std::size_t(i)] = char(v >> (56 - 8 * i));
}

// Byte offsets of the v2 block of a well-formed file (computed independently of the reader).
struct Layout {
    std::size_t h2 = 0;        // v2 header
    std::size_t trans = 0;     // transition times
    std::size_t idx = 0;       // type indices
    std::size_t types = 0;     // ttinfo records
    std::size_t chars = 0;     // abbreviations
    std::size_t isstd = 0;
    std::size_t isut = 0;
    std::size_t footer = 0;    // the leading '\n'
    std::uint32_t timecnt = 0, typecnt = 0, charcnt = 0, isstdcnt = 0, isutcnt = 0;
};
Layout layoutOf(const std::string& s) {
    Layout L;
    const std::uint64_t v1 = std::uint64_t(rd32(s, 32)) * 5 + std::uint64_t(rd32(s, 36)) * 6 + rd32(s, 40) + std::uint64_t(rd32(s, 28)) * 8 +
                             rd32(s, 24) + rd32(s, 20);
    L.h2 = 44 + std::size_t(v1);
    L.isutcnt = rd32(s, L.h2 + 20);
    L.isstdcnt = rd32(s, L.h2 + 24);
    L.timecnt = rd32(s, L.h2 + 32);
    L.typecnt = rd32(s, L.h2 + 36);
    L.charcnt = rd32(s, L.h2 + 40);
    L.trans = L.h2 + 44;
    L.idx = L.trans + 8 * std::size_t(L.timecnt);
    L.types = L.idx + L.timecnt;
    L.chars = L.types + 6 * std::size_t(L.typecnt);
    L.isstd = L.chars + L.charcnt;
    L.isut = L.isstd + L.isstdcnt;
    L.footer = L.isut + L.isutcnt;
    return L;
}

QString codeOf(const std::string& bytes) {
    const common::Result<TzifData> r = parseTzif(bytes);
    return r.ok() ? QStringLiteral("ok") : QString::fromStdString(r.error().code);
}

// Deterministic PRNG (xorshift64*), so a fuzz failure reproduces.
struct Rng {
    std::uint64_t s;
    std::uint64_t next() {
        s ^= s >> 12;
        s ^= s << 25;
        s ^= s >> 27;
        return s * 2685821657736338717ULL;
    }
    std::size_t below(std::size_t n) { return n == 0 ? 0 : std::size_t(next() % n); }
};

// Exercise a zone built from fuzzed bytes; nothing may crash or trip the sanitizers.
void exercise(const Zone& z, Rng& rng) {
    for (int i = 0; i < 4; ++i) {
        const std::int64_t t = std::int64_t(rng.next() % 20000000000ULL) - 10000000000LL;
        (void)z.offsetSecondsAtSeconds(t);
        (void)z.wallAt(common::UtcMs{t * 1000});
        common::CivilDateTime w;
        w.date = common::CivilDate{int(1900 + rng.below(300)), int(1 + rng.below(12)), int(1 + rng.below(28))};
        w.hour = int(rng.below(24));
        (void)z.fromWall(w);
    }
    (void)z.transitionsBetween(0, 4000000000LL);
}

}  // namespace

class TestTzif : public QObject {
    Q_OBJECT
private slots:
    void everyBundledZoneParses() {
        int n = 0;
        QDirIterator it(kTzDir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (path.endsWith(QLatin1String("manifest.json"))) continue;
            const QString name = path.mid(kTzDir.size() + 1);
            const common::Result<Zone> z = loadZone(kTzDir, name);
            QVERIFY2(z.ok(), qPrintable(name + QLatin1Char(' ') + (z.ok() ? QString() : QString::fromStdString(z.error().message))));
            QVERIFY2(z.value().data().hasFooter, qPrintable(name));
            ++n;
        }
        QCOMPARE(n, 359);  // content/tz/manifest.json zoneCount
    }

    void everyStrictPrefixRejected() {
        for (const char* zone : {"America/New_York", "Asia/Baghdad", "UTC", "Australia/Sydney"}) {
            const std::string full = readFile(kTzDir + QLatin1Char('/') + QLatin1String(zone));
            QVERIFY(parseTzif(full).ok());
            for (std::size_t len = 0; len < full.size(); ++len) {
                const common::Result<TzifData> r = parseTzif(reinterpret_cast<const unsigned char*>(full.data()), len);
                QVERIFY2(!r.ok(), qPrintable(QStringLiteral("%1 prefix %2 accepted").arg(QLatin1String(zone)).arg(len)));
            }
        }
        QCOMPARE(QString::fromStdString(parseTzif(nullptr, 0).error().code), QStringLiteral("tzif.truncated"));
    }

    void malformedCorpus() {
        const std::string good = readFile(kTzDir + QStringLiteral("/America/New_York"));
        const Layout L = layoutOf(good);
        QVERIFY(L.timecnt > 2 && L.typecnt > 1 && L.isstdcnt == L.typecnt && L.isutcnt == L.typecnt);
        QCOMPARE(good[L.footer], '\n');
        QCOMPARE(codeOf(good), QStringLiteral("ok"));
        auto mut = [&](auto f) {
            std::string s = good;
            f(s);
            return codeOf(s);
        };

        // magic and version
        QCOMPARE(mut([](std::string& s) { s[0] = 'X'; }), QStringLiteral("tzif.bad_magic"));
        QCOMPARE(mut([&](std::string& s) { s[L.h2 + 1] = 'X'; }), QStringLiteral("tzif.bad_magic"));
        QCOMPARE(mut([](std::string& s) { s[4] = '\0'; }), QStringLiteral("tzif.v1_unsupported"));
        QCOMPARE(mut([](std::string& s) { s[4] = '9'; }), QStringLiteral("tzif.bad_version"));
        QCOMPARE(mut([&](std::string& s) { s[L.h2 + 4] = (good[4] == '2') ? '3' : '2'; }), QStringLiteral("tzif.bad_version"));

        // oversized counts, each of the six, in the v1 header (they size the block that is skipped) and in the v2 header
        for (std::size_t field = 20; field <= 40; field += 4) {
            QCOMPARE(mut([&](std::string& s) { wr32(s, field, 0xFFFFFFFFu); }), QStringLiteral("tzif.truncated"));
            const QString c2 = mut([&](std::string& s) { wr32(s, L.h2 + field, 0xFFFFFFFFu); });
            QVERIFY2(c2 == QLatin1String("tzif.bad_counts") || c2 == QLatin1String("tzif.leap_unsupported") ||
                         c2 == QLatin1String("tzif.truncated"),
                     qPrintable(c2));
            QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + field, 0x7FFFFFFFu); }) == QLatin1String("ok"), false);
        }
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 32, 0xFFFFFFFFu); }), QStringLiteral("tzif.truncated"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 36, 0); }), QStringLiteral("tzif.bad_counts"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 36, 257); }), QStringLiteral("tzif.bad_counts"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 40, 0); }), QStringLiteral("tzif.bad_counts"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 20, 1); }), QStringLiteral("tzif.bad_counts"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 24, 1); }), QStringLiteral("tzif.bad_counts"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 28, 1); }), QStringLiteral("tzif.leap_unsupported"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.h2 + 32, L.timecnt + 1000); }), QStringLiteral("tzif.truncated"));

        // transitions
        QCOMPARE(mut([&](std::string& s) { wr64(s, L.trans + 8, 0x8000000000000000ULL); }), QStringLiteral("tzif.time_out_of_range"));
        QCOMPARE(mut([&](std::string& s) { wr64(s, L.trans, 0x7FFFFFFFFFFFFFFFULL); }), QStringLiteral("tzif.time_out_of_range"));
        QCOMPARE(mut([&](std::string& s) { std::memcpy(&s[L.trans + 8], &good[L.trans], 8); }), QStringLiteral("tzif.not_ascending"));
        QCOMPARE(mut([&](std::string& s) { std::memcpy(&s[L.trans], &good[L.trans + 16], 8); }), QStringLiteral("tzif.not_ascending"));
        QCOMPARE(mut([&](std::string& s) { s[L.idx + 3] = char(L.typecnt); }), QStringLiteral("tzif.bad_type_index"));
        QCOMPARE(mut([&](std::string& s) { s[L.idx] = char(0xFF); }), QStringLiteral("tzif.bad_type_index"));

        // types
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.types, 0x80000000u); }), QStringLiteral("tzif.bad_type"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.types, 93600u); }), QStringLiteral("tzif.bad_type"));
        QCOMPARE(mut([&](std::string& s) { wr32(s, L.types, std::uint32_t(-90000)); }), QStringLiteral("tzif.bad_type"));
        QCOMPARE(mut([&](std::string& s) { s[L.types + 4] = 2; }), QStringLiteral("tzif.bad_type"));
        QCOMPARE(mut([&](std::string& s) { s[L.types + 5] = char(L.charcnt); }), QStringLiteral("tzif.bad_abbreviation"));
        QCOMPARE(mut([&](std::string& s) { s[L.chars + L.charcnt - 1] = 'X'; }), QStringLiteral("tzif.bad_abbreviation"));

        // indicators
        QCOMPARE(mut([&](std::string& s) { s[L.isstd] = 2; }), QStringLiteral("tzif.bad_indicator"));
        QCOMPARE(mut([&](std::string& s) { s[L.isut] = 2; }), QStringLiteral("tzif.bad_indicator"));
        QCOMPARE(mut([&](std::string& s) {
                     s[L.isstd] = 0;
                     s[L.isut] = 1;
                 }),
                 QStringLiteral("tzif.bad_indicator"));

        // footer
        QCOMPARE(mut([&](std::string& s) { s[L.footer] = 'X'; }), QStringLiteral("tzif.bad_footer"));
        QCOMPARE(mut([&](std::string& s) { s.back() = 'X'; }), QStringLiteral("tzif.bad_footer"));
        QCOMPARE(mut([&](std::string& s) { s[L.footer + 2] = '\x01'; }), QStringLiteral("tzif.bad_footer"));
        QCOMPARE(mut([&](std::string& s) { s[L.footer + 2] = char(0xC3); }), QStringLiteral("tzif.bad_footer"));
        QCOMPARE(mut([&](std::string& s) { s[L.footer + 4] = '!'; }), QStringLiteral("tzif.bad_footer"));  // "EST5" -> "EST!"
        QCOMPARE(mut([&](std::string& s) { s.push_back('x'); }), QStringLiteral("tzif.trailing_data"));
        QCOMPARE(mut([&](std::string& s) { s += "\n"; }), QStringLiteral("tzif.trailing_data"));
        QCOMPARE(mut([&](std::string& s) { s.insert(L.footer + 1, std::string(300, 'A')); }), QStringLiteral("tzif.bad_footer"));

        // size cap: a valid prefix padded to beyond the cap is refused before anything is read
        QCOMPARE(mut([&](std::string& s) { s.resize(kTzifMaxBytes + 1, '\n'); }), QStringLiteral("tzif.too_large"));

        // empty footer: the parser accepts it, but a zone with transitions refuses to guess past its table
        {
            std::string s = good.substr(0, L.footer) + "\n\n";
            QCOMPARE(codeOf(s), QStringLiteral("ok"));
            const common::Result<Zone> z = Zone::fromBytes(s, "x");
            QVERIFY(!z.ok());
            QCOMPARE(QString::fromStdString(z.error().code), QStringLiteral("zone.no_footer"));
        }
    }

    void mutationFuzzNeverCrashes() {
        std::string seeds[3] = {readFile(kTzDir + QStringLiteral("/America/New_York")), readFile(kTzDir + QStringLiteral("/Asia/Gaza")),
                                readFile(kTzDir + QStringLiteral("/UTC"))};
        Rng rng{0x9E3779B97F4A7C15ULL};
        int accepted = 0, rejected = 0;
        for (int iter = 0; iter < 30000; ++iter) {
            std::string s = seeds[iter % 3];
            const int kind = int(rng.below(5));
            if (kind == 0) {  // flip a few bytes anywhere
                for (std::size_t k = 0, n = 1 + rng.below(8); k < n; ++k) s[rng.below(s.size())] = char(rng.next());
            } else if (kind == 1) {  // hit a header count with a random or extreme value
                const Layout L = layoutOf(seeds[iter % 3]);
                const std::size_t base = rng.below(2) ? 0 : L.h2;
                const std::uint32_t vals[] = {0u, 1u, 0xFFFFFFFFu, 0x80000000u, 0x7FFFFFFFu, std::uint32_t(rng.next())};
                wr32(s, base + 20 + 4 * rng.below(6), vals[rng.below(6)]);
            } else if (kind == 2) {  // truncate
                s.resize(rng.below(s.size()));
            } else if (kind == 3) {  // insert or delete a run
                const std::size_t at = rng.below(s.size());
                if (rng.below(2)) s.insert(at, std::string(1 + rng.below(16), char(rng.next())));
                else s.erase(at, 1 + rng.below(16));
            } else {  // random bytes after a valid-looking magic
                s.assign(44 + rng.below(512), '\0');
                for (char& c : s) c = char(rng.next());
                std::memcpy(&s[0], "TZif2", 5);
            }
            const common::Result<Zone> z = Zone::fromBytes(s, "fuzz");
            if (z.ok()) {
                ++accepted;
                exercise(z.value(), rng);
            } else {
                ++rejected;
            }
        }
        qInfo("fuzz: accepted=%d rejected=%d", accepted, rejected);
        QVERIFY(rejected > 10000);
    }
};

QTEST_APPLESS_MAIN(TestTzif)
#include "test_time_tzif.moc"
