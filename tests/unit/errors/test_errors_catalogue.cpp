// The error catalogue and its completeness gate: this test reads every .h/.cpp under core/ (except core/errors, which holds the
// catalogue itself, and core/third_party), finds every string literal shaped like an error code ("area.reason"), and fails when one
// has no catalogue entry. Message quality rules (Arabic, no digits, no developer words, wall-text safe, unique support numbers) are
// checked on every entry.
//
// How a code is recognised (FAIL CLOSED: a literal is a code unless it is explicitly excused):
//   * comments are removed first; string literals (including raw strings) are read by a small lexer;
//   * a literal that is exactly "<lower_snake>.<lower_snake>" is a code. Excused: the area "mithnah" (Qt logging categories) and file
//     names (a suffix like json/log/txt) that do NOT stand on a line with Error/failure/fail/err/kErr/code in it; the three config
//     field paths location.name/lat/lng (kNotErrorCodes) and the "features." + name path prefix;
//   * "<area>." followed by `+` builds a code at run time ("regions." + code): the area must then have a helper call fail("suffix")
//     in the same file, and each suffix is a code. A concatenation with no such calls is reported as unresolvable and fails the test.
// Not visible to a static scan, said plainly: codes that are forwarded at run time (memory_file_ops.cpp passes the injected `r.code`
// through, but the injected codes are the storage constants above) and codes built any other way than the two forms above.
#include <QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>

#include "common/wall_text.h"
#include "errors/catalogue.h"

using namespace mithnah;

namespace {

struct Literal {
    QString text;
    QString line;     // the source line the literal stands on (comments removed)
    bool plusFollows; // `"x." +` or `std::string("x.") +`
};

// Source -> string literals, comments dropped. Handles "..." with escapes, '...' char literals, R"d(...)d" raw strings, // and /* */.
QVector<Literal> literalsOf(const QString& src) {
    QVector<Literal> out;
    QString code;  // source with comments blanked, to cut the "line" context from
    code.reserve(src.size());
    const int n = src.size();
    struct Pending { int start; int end; QString text; };
    QVector<Pending> found;
    int i = 0;
    while (i < n) {
        const QChar c = src[i];
        if (c == QLatin1Char('/') && i + 1 < n && src[i + 1] == QLatin1Char('/')) {
            while (i < n && src[i] != QLatin1Char('\n')) { code += QLatin1Char(' '); ++i; }
        } else if (c == QLatin1Char('/') && i + 1 < n && src[i + 1] == QLatin1Char('*')) {
            code += QStringLiteral("  ");
            i += 2;
            while (i < n && !(src[i] == QLatin1Char('*') && i + 1 < n && src[i + 1] == QLatin1Char('/'))) { code += src[i] == QLatin1Char('\n') ? QLatin1Char('\n') : QLatin1Char(' '); ++i; }
            code += QStringLiteral("  ");
            i += 2;
        } else if (c == QLatin1Char('R') && i + 1 < n && src[i + 1] == QLatin1Char('"') && (i == 0 || !src[i - 1].isLetterOrNumber())) {
            const int dstart = i + 2;
            int p = dstart;
            while (p < n && src[p] != QLatin1Char('(')) ++p;
            const QString closing = QLatin1Char(')') + src.mid(dstart, p - dstart) + QLatin1Char('"');
            const int end = src.indexOf(closing, p + 1);
            const int stop = end < 0 ? n : end;
            found.push_back({i, stop + closing.size(), src.mid(p + 1, stop - p - 1)});
            for (int k = i; k < qMin(n, stop + closing.size()); ++k) code += src[k] == QLatin1Char('\n') ? QLatin1Char('\n') : QLatin1Char('_');
            i = stop + closing.size();
        } else if (c == QLatin1Char('"')) {
            const int start = i++;
            QString text;
            while (i < n && src[i] != QLatin1Char('"') && src[i] != QLatin1Char('\n')) {
                if (src[i] == QLatin1Char('\\') && i + 1 < n) { text += src[i]; ++i; }
                text += src[i];
                ++i;
            }
            ++i;  // closing quote
            found.push_back({start, i, text});
            for (int k = start; k < qMin(n, i); ++k) code += src[k];
        } else if (c == QLatin1Char('\'')) {
            code += c;
            ++i;
            // digit separator (1'000) or a char literal: copy up to the closing quote on the same line, at most 4 chars
            int k = i;
            while (k < n && k - i < 4 && src[k] != QLatin1Char('\'') && src[k] != QLatin1Char('\n')) ++k;
            if (k < n && src[k] == QLatin1Char('\'') && !(i > 1 && src[i - 2].isDigit())) {
                for (int m = i; m <= k; ++m) code += src[m];
                i = k + 1;
            }
        } else {
            code += c;
            ++i;
        }
    }
    for (const Pending& p : found) {
        Literal l;
        l.text = p.text;
        const int ls = code.lastIndexOf(QLatin1Char('\n'), p.start) + 1;
        int le = code.indexOf(QLatin1Char('\n'), p.end);
        if (le < 0) le = code.size();
        l.line = code.mid(ls, le - ls);
        // "area." + x, std::string("area.") + x, QStringLiteral("area.") + x, "area." "x": a code built at run time
        int q = p.end;
        auto skipBlanks = [&] { while (q < n && (src[q] == QLatin1Char(' ') || src[q] == QLatin1Char('\t') || src[q] == QLatin1Char('\n'))) ++q; };
        skipBlanks();
        if (q < n && src[q] == QLatin1Char(')')) { ++q; skipBlanks(); }
        l.plusFollows = q < n && (src[q] == QLatin1Char('+') || src[q] == QLatin1Char('"'));
        out.push_back(l);
    }
    return out;
}

const QRegularExpression& codeShape() {
    static const QRegularExpression re(QStringLiteral("^[a-z][a-z0-9]*(_[a-z0-9]+)*\\.[a-z][a-z0-9]*(_[a-z0-9]+)*$"));
    return re;
}
const QRegularExpression& prefixShape() {
    static const QRegularExpression re(QStringLiteral("^([a-z][a-z0-9]*(_[a-z0-9]+)*)\\.$"));
    return re;
}

bool isFileSuffix(const QString& s) {
    static const QSet<QString> k = {QStringLiteral("json"), QStringLiteral("log"), QStringLiteral("txt"), QStringLiteral("png"),
                                    QStringLiteral("tmp"), QStringLiteral("bak"), QStringLiteral("gz"), QStringLiteral("inc"),
                                    QStringLiteral("h"), QStringLiteral("cpp"), QStringLiteral("exe"), QStringLiteral("dll"),
                                    QStringLiteral("ini"), QStringLiteral("md"), QStringLiteral("html"), QStringLiteral("js"),
                                    QStringLiteral("csv"), QStringLiteral("zip")};
    return k.contains(s);
}

// Literals shaped like a code that are not one: dotted CONFIG FIELD PATHS (core/config diff labels and validation issues). Add a path
// here only after checking it names a config field; an error code must get a catalogue entry instead.
const QSet<QString>& kNotErrorCodes() {
    static const QSet<QString> k = {QStringLiteral("location.name"), QStringLiteral("location.lat"), QStringLiteral("location.lng")};
    return k;
}

bool errorContext(const QString& line) {
    static const QRegularExpression re(QStringLiteral("Error|failure|\\bfail\\(|\\berr\\(|kErr|code"));
    return re.match(line).hasMatch();
}

struct ScanResult {
    QSet<QString> codes;
    QStringList unresolved;   // "file: \"area.\" + ..." with no fail("x") helper calls
    int filesScanned = 0;
};

ScanResult scanTree(const QString& coreDir) {
    ScanResult r;
    QDirIterator it(coreDir, QStringList() << QStringLiteral("*.h") << QStringLiteral("*.cpp") << QStringLiteral("*.hpp") << QStringLiteral("*.inc"),
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString rel = QDir(coreDir).relativeFilePath(path);
        if (rel.startsWith(QStringLiteral("errors/")) || rel.startsWith(QStringLiteral("third_party/"))) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        ++r.filesScanned;
        const QString src = QString::fromUtf8(f.readAll());
        const QVector<Literal> lits = literalsOf(src);
        QStringList prefixes;
        QSet<QString> helperSuffixes;
        static const QRegularExpression helperCall(QStringLiteral("\\bfail\\(\"([a-z][a-z0-9_]*)\""));
        auto hit = helperCall.globalMatch(src);
        while (hit.hasNext()) helperSuffixes.insert(hit.next().captured(1));
        for (const Literal& l : lits) {
            if (l.plusFollows) {
                const auto pm = prefixShape().match(l.text);
                if (pm.hasMatch()) { prefixes << pm.captured(1); continue; }
            }
            if (!codeShape().match(l.text).hasMatch()) continue;
            const QString area = l.text.section(QLatin1Char('.'), 0, 0);
            const QString reason = l.text.section(QLatin1Char('.'), 1);
            if (area == QLatin1String("mithnah")) continue;  // Qt logging categories ("mithnah.prayer")
            if (isFileSuffix(reason) && !errorContext(l.line)) continue;  // a file name such as config.json
            if (kNotErrorCodes().contains(l.text)) continue;
            if (l.text == QLatin1String("update.auto")) continue;  // a config field path (core/config/schema.cpp), not a code
            r.codes.insert(l.text);
        }
        for (const QString& area : prefixes) {
            if (area == QLatin1String("features")) continue;  // "features." + name: config field paths (core/config/schema.cpp), not codes
            if (helperSuffixes.isEmpty()) {
                r.unresolved << rel + QStringLiteral(": \"") + area + QStringLiteral(".\" + ... has no fail(\"suffix\") calls to resolve");
                continue;
            }
            for (const QString& s : helperSuffixes) r.codes.insert(area + QLatin1Char('.') + s);
        }
    }
    return r;
}

// core/ of the repository, or another tree for a dry run (MITHNAH_CORE_SCAN_DIR=/path/to/core ctest -R test_errors_catalogue).
QString coreDir() {
    const QString o = qEnvironmentVariable("MITHNAH_CORE_SCAN_DIR");
    return o.isEmpty() ? QStringLiteral(MITHNAH_SOURCE_DIR "/core") : o;
}

QStringList missingFrom(const QSet<QString>& codes) {
    QStringList missing;
    for (const QString& c : codes)
        if (!errors::hasEntry(c.toStdString())) missing << c;
    missing.sort();
    return missing;
}

void writeFile(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) qFatal("cannot write %s", qPrintable(path));
    f.write(bytes);
}

}  // namespace

class TestErrorsCatalogue : public QObject {
    Q_OBJECT
private slots:
    // ---- the gate ----
    void everyErrorCodeInCoreHasACatalogueEntry() {
        const ScanResult r = scanTree(coreDir());
        QVERIFY2(r.unresolved.isEmpty(), qPrintable(r.unresolved.join(QLatin1Char('\n'))));
        const QStringList missing = missingFrom(r.codes);
        for (const QString& m : missing) qWarning("no catalogue entry for error code: %s", qPrintable(m));  // QtTest cuts long messages
        QVERIFY2(missing.isEmpty(),
                 qPrintable(QString::number(missing.size()) +
                            QStringLiteral(" error code(s) in core/ without a catalogue entry; add each to core/errors/messages_ar.cpp "
                                           "with the next free support number of its area (catalogue.h). First: ") +
                            missing.mid(0, 8).join(QStringLiteral(", "))));
        qInfo("catalogue gate: %d files scanned, %d codes found, %d entries in the catalogue", r.filesScanned, int(r.codes.size()),
              int(errors::allEntries().size()));
        if (qEnvironmentVariableIsSet("MITHNAH_LIST_CODES")) {
            QStringList all = r.codes.values();
            all.sort();
            qInfo("codes: %s", qPrintable(all.join(QLatin1Char(' '))));
        }
    }

    // The scan must not pass by finding nothing: one known code per way a code can be written, and a floor on the count.
    void scannerFindsEveryFormOfCodeDefinition() {
        const ScanResult r = scanTree(QStringLiteral(MITHNAH_SOURCE_DIR "/core"));
        const QStringList expected = {
            QStringLiteral("time.proposal_expired"),   // Error{"..."}
            QStringLiteral("events.json_invalid"),     // Result<T>::failure("...")
            QStringLiteral("tzif.truncated"),          // local helper fail("...")
            QStringLiteral("hijri.invalid_date"),      // common::Status::failure / Result<...>::failure
            QStringLiteral("storage.io"),              // inline constexpr const char kErrIo[] = "..."
            QStringLiteral("prayer.bad_location"),     // constexpr const char* kBadLocation = "..." in namespace errors
            QStringLiteral("regions.json"),            // "regions." + code, resolved through fail("json"); also a file-name look-alike
            QStringLiteral("regions.priority"),
            QStringLiteral("store.write_failed"),      // a code in a header (time_source.h)
            QStringLiteral("posixtz.bad_offset"),
        };
        for (const QString& c : expected) QVERIFY2(r.codes.contains(c), qPrintable(c));
        QVERIFY2(r.codes.size() >= 60, qPrintable(QString::number(r.codes.size())));
        QVERIFY(r.filesScanned >= 40);
        QVERIFY2(!r.codes.contains(QStringLiteral("area.reason")), "doc comment example must not count");
        QVERIFY2(!r.codes.contains(QStringLiteral("mithnah.prayer")), "logging categories are not codes");
    }

    // The scanner on a made-up tree: it must flag a missing entry, ignore comments and file names, and refuse an unresolvable
    // concatenation. (Proves the gate can fail.)
    void scannerFlagsWhatItShould() {
        QTemporaryDir tmp;
        const QString core = tmp.path() + QStringLiteral("/core");
        writeFile(core + QStringLiteral("/demo/a.cpp"), R"CPP(
// "ghost.in_comment" is only a comment
/* "ghost.in_block" */
#include "demo/a.h"
const char* kFile = "config.json";            // a file name: excused
auto e1() { return common::Error{"demo.brand_new_code", "x"}; }
auto e2() { return Result<int>::failure("demo.second_new_code", "x"); }
const char* raw = R"X(not.a_code "quoted.inside")X";
auto e3() { return fail("demo.third"); }
auto e4() { return Error{"demo.config_json", "x"}; }
)CPP");
        writeFile(core + QStringLiteral("/demo/b.cpp"), R"CPP(
auto f(const std::string& s) { return Error{"dyn." + s, "x"}; }
)CPP");
        writeFile(core + QStringLiteral("/errors/ignored.cpp"), "auto x = \"errors.skipped_dir\";\n");
        const ScanResult r = scanTree(core);
        QVERIFY(r.codes.contains(QStringLiteral("demo.brand_new_code")));
        QVERIFY(r.codes.contains(QStringLiteral("demo.second_new_code")));
        QVERIFY(r.codes.contains(QStringLiteral("demo.third")));
        QVERIFY(r.codes.contains(QStringLiteral("demo.config_json")));
        QVERIFY(!r.codes.contains(QStringLiteral("ghost.in_comment")));
        QVERIFY(!r.codes.contains(QStringLiteral("ghost.in_block")));
        QVERIFY(!r.codes.contains(QStringLiteral("config.json")));
        QVERIFY(!r.codes.contains(QStringLiteral("not.a_code")));
        QVERIFY(!r.codes.contains(QStringLiteral("errors.skipped_dir")));
        QCOMPARE(r.unresolved.size(), 1);
        QVERIFY(r.unresolved[0].contains(QStringLiteral("dyn.")));
        QCOMPARE(missingFrom(r.codes), (QStringList{QStringLiteral("demo.brand_new_code"), QStringLiteral("demo.config_json"),
                                                    QStringLiteral("demo.second_new_code"), QStringLiteral("demo.third")}));
    }

    // ---- the entries ----
    void entriesAreWellFormed() {
        QSet<QString> codes;
        QSet<int> numbers;
        static const QRegularExpression latin(QStringLiteral("[A-Za-z]"));
        for (const errors::Entry& e : errors::allEntries()) {
            const QString code = QString::fromStdString(e.code);
            QVERIFY2(!codes.contains(code), qPrintable(QStringLiteral("duplicate code ") + code));
            codes.insert(code);
            QVERIFY2(!numbers.contains(e.supportNumber), qPrintable(QStringLiteral("duplicate support number for ") + code));
            numbers.insert(e.supportNumber);
            QVERIFY2(e.supportNumber >= 1000 && e.supportNumber <= 9999, qPrintable(code));
            QVERIFY2(code == QLatin1String("unknown") || codeShape().match(code).hasMatch(), qPrintable(code));
            for (const QString& text : {e.title, e.hint}) {
                QVERIFY2(!text.isEmpty(), qPrintable(code));
                QVERIFY2(common::isWallText(text), qPrintable(code));
                QVERIFY2(!latin.match(text).hasMatch(), qPrintable(code + QStringLiteral(": Latin letters (developer terms) in the text")));
                for (const QChar ch : text) {
                    QVERIFY2(!ch.isDigit(), qPrintable(code + QStringLiteral(": a digit in the text")));
                    QVERIFY2(ch.unicode() < 0x0600 || ch.unicode() > 0x06FF || ch.script() == QChar::Script_Arabic || ch.isPunct() || ch.isMark(),
                             qPrintable(code));
                }
            }
            QVERIFY2(e.hint.endsWith(QLatin1Char('.')), qPrintable(code + QStringLiteral(": a hint is a sentence ending in a full stop")));
        }
        // numbers follow the allocation in catalogue.h (area -> thousands digit)
        const QHash<QString, int> thousands = {
            {QStringLiteral("storage"), 1}, {QStringLiteral("store"), 1}, {QStringLiteral("time"), 2}, {QStringLiteral("zone"), 2},
            {QStringLiteral("tzif"), 2}, {QStringLiteral("posixtz"), 2}, {QStringLiteral("hijri"), 3}, {QStringLiteral("prayer"), 4},
            {QStringLiteral("regions"), 4}, {QStringLiteral("events"), 5}, {QStringLiteral("autocontent"), 5}, {QStringLiteral("config"), 6},
            {QStringLiteral("security"), 7}, {QStringLiteral("session"), 7}, {QStringLiteral("legacy_import"), 8}, {QStringLiteral("content"), 8},
            {QStringLiteral("log"), 9}, {QStringLiteral("diagnostics"), 9},
            {QStringLiteral("slideshow"), 8}, {QStringLiteral("tracker"), 8}, {QStringLiteral("update"), 9},
            {QStringLiteral("geo"), 4}};
        for (const errors::Entry& e : errors::allEntries()) {
            if (e.code == "unknown") { QCOMPARE(e.supportNumber, 9000); continue; }
            const QString area = QString::fromStdString(e.code).section(QLatin1Char('.'), 0, 0);
            QVERIFY2(thousands.contains(area), qPrintable(QStringLiteral("area without an allocated range: ") + area));
            QCOMPARE(e.supportNumber / 1000, thousands.value(area));
        }
    }

    void supportNumbersAreStable() {
        // The WHOLE table, written down on purpose: a support number is a promise to the people who read it over the phone, and
        // changing or reusing one is a decision, not a side effect of inserting a row. A new code adds a line here; nothing else moves.
        struct Pinned { const char* code; int number; };
        static const Pinned kPinned[] = {
        {"storage.not_found", 1001},
        {"storage.transient", 1002},
        {"storage.no_space", 1003},
        {"storage.io", 1004},
        {"storage.corrupt", 1005},
        {"storage.read_only", 1006},
        {"storage.invalid_payload", 1007},
        {"storage.last_good_stale", 1009},
        {"store.write_failed", 1008},
        {"time.no_pending_proposal", 2001},
        {"time.proposal_mismatch", 2002},
        {"time.proposal_expired", 2003},
        {"time.clock_before_build", 2004},
        {"zone.bad_name", 2010},
        {"zone.not_found", 2011},
        {"zone.read_failed", 2012},
        {"zone.no_footer", 2013},
        {"zone.invalid_fields", 2014},
        {"zone.wall_unmappable", 2015},
        {"tzif.too_large", 2100},
        {"tzif.truncated", 2101},
        {"tzif.bad_magic", 2102},
        {"tzif.v1_unsupported", 2103},
        {"tzif.bad_version", 2104},
        {"tzif.bad_counts", 2105},
        {"tzif.leap_unsupported", 2106},
        {"tzif.time_out_of_range", 2107},
        {"tzif.not_ascending", 2108},
        {"tzif.bad_type_index", 2109},
        {"tzif.bad_type", 2110},
        {"tzif.bad_abbreviation", 2111},
        {"tzif.bad_indicator", 2112},
        {"tzif.bad_footer", 2113},
        {"tzif.trailing_data", 2114},
        {"posixtz.empty", 2200},
        {"posixtz.too_long", 2201},
        {"posixtz.bad_name", 2202},
        {"posixtz.bad_offset", 2203},
        {"posixtz.missing_rule", 2204},
        {"posixtz.bad_rule", 2205},
        {"posixtz.trailing_text", 2206},
        {"hijri.invalid_date", 3001},
        {"hijri.out_of_range", 3002},
        {"hijri.no_such_day", 3003},
        {"hijri.correction_invalid", 3004},
        {"hijri.correction_out_of_range", 3005},
        {"hijri.correction_conflict", 3006},
        {"hijri.table_corrupt", 3010},
        {"hijri.shipped_out_of_range", 3011},
        {"hijri.shipped_duplicate", 3012},
        {"hijri.shipped_implausible", 3013},
        {"hijri.shipped_conflict", 3014},
        {"prayer.bad_location", 4001},
        {"prayer.bad_method", 4002},
        {"prayer.bad_date", 4003},
        {"prayer.polar_latitude", 4004},
        {"prayer.invalid_result", 4005},
        {"prayer.out_of_order", 4006},
        {"regions.json", 4100},
        {"regions.schema", 4101},
        {"regions.regions", 4102},
        {"regions.method", 4103},
        {"regions.box", 4104},
        {"regions.priority", 4105},
        {"regions.fallback", 4106},
        {"regions.read_failed", 4107},   // ruling 820
        {"geo.empty", 4201},
        {"geo.short_link", 4202},
        {"geo.short_plus_code", 4203},
        {"geo.no_coordinates", 4204},
        {"geo.out_of_range", 4205},
        {"geo.too_long", 4206},
        {"events.json_invalid", 5001},
        {"events.read_failed", 5002},
        {"events.field_invalid", 5003},
        {"events.duplicate_id", 5004},
        {"autocontent.json_invalid", 5010},
        {"autocontent.read_failed", 5011},
        {"autocontent.field_invalid", 5012},
        {"config.invalid_value", 6001},
        {"config.read_only", 6002},
        {"config.unavailable", 6003},
        {"config.not_loaded", 6004},
        {"config.wrong_thread", 6005},
        {"config.nothing_to_undo", 6006},
        {"config.save_failed", 6007},
        {"config.migration_failed", 6008},
        {"security.pin_format", 7001},
        {"security.pin_wrong", 7002},
        {"security.pin_locked", 7003},
        {"security.pin_not_set", 7004},
        {"security.unavailable", 7005},
        {"security.read_only", 7006},
        {"security.storage", 7007},
        {"security.internal", 7008},
        {"security.device_limit", 7010},
        {"security.device_name", 7011},
        {"security.device_unknown", 7012},
        {"security.auth_failed", 7013},
        {"security.pin_check_stale", 7014},
        {"security.pin_check_busy", 7015},
        {"session.invalid", 7020},
        {"legacy_import.too_large", 8001},
        {"legacy_import.corrupt", 8002},
        {"legacy_import.future_schema", 8003},
        {"legacy_import.transient", 8004},
        {"legacy_import.io", 8005},
        {"legacy_import.city_table", 8006},
        {"legacy_import.pin_dropped", 8010},
        {"legacy_import.kiosk_lock_off", 8011},
        {"legacy_import.hijri_offset_dropped", 8012},
        {"legacy_import.calendar_remapped", 8013},
        {"legacy_import.calendar_day_shift", 8014},
        {"legacy_import.location_invalid", 8015},
        {"legacy_import.location_name_replaced", 8016},
        {"legacy_import.zone_from_nearest_city", 8017},
        {"legacy_import.adjustment_reset", 8018},
        {"legacy_import.text_cleaned", 8019},
        {"legacy_import.text_dropped", 8020},
        {"legacy_import.marja_unknown", 8021},
        {"legacy_import.gps_provenance_dropped", 8022},
        {"content.id_invalid", 8101},
        {"content.title_empty", 8102},
        {"content.title_too_long", 8103},
        {"content.source_too_long", 8104},
        {"content.body_empty", 8105},
        {"content.body_too_long", 8106},
        {"content.tab_full", 8107},
        {"content.id_exists", 8108},
        {"content.not_found", 8109},
        {"content.not_loaded", 8110},
        {"content.import_too_large", 8111},
        {"content.import_invalid", 8112},
        {"content.import_version", 8113},
        {"content.item_invalid", 8114},
        {"content.pack_io", 8201},
        {"content.pack_bad_header", 8202},
        {"content.pack_bad_flags", 8203},
        {"content.pack_bad_index", 8204},
        {"content.pack_bad_record", 8205},
        {"content.pack_not_found", 8206},
        {"content.pack_bad_deck", 8207},
        {"content.deck_bad_json", 8208},
        {"content.deck_bad_shape", 8209},
        {"content.library_not_found", 8210},
        {"content.library_bad_data", 8211},
        {"content.tasbih_bad", 8212},
        {"slideshow.bad_deck", 8301},
        {"slideshow.empty_deck", 8302},
        {"slideshow.too_many_pages", 8303},
        {"tracker.bad_rakahs", 8311},
        {"log.open_failed", 9001},
        {"diagnostics.destination_unavailable", 9010},
        {"diagnostics.write_failed", 9011},
        {"update.open_failed", 9101},
        {"update.not_a_package", 9102},
        {"update.too_large", 9103},
        {"update.unsigned", 9104},
        {"update.no_trusted_key", 9105},
        {"update.bad_signature", 9106},
        {"update.bad_manifest", 9107},
        {"update.bad_path", 9108},
        {"update.wrong_product", 9109},
        {"update.not_newer", 9110},
        {"update.bad_version", 9111},
        {"update.wrong_base", 9112},
        {"update.package_mismatch", 9113},
        {"update.hash_mismatch", 9114},
        {"update.io", 9115},
        {"update.cancelled", 9116},
        {"update.not_confirmed", 9117},
        {"update.bad_feed", 9121},
        {"update.no_package", 9122},
        {"update.url_refused", 9123},
        {"update.http_status", 9124},
        {"update.transport", 9125},
        {"update.download_mismatch", 9126},
        {"update.needs_attention", 9127},
        {"update.restarting", 9128},
        };
        QCOMPARE(int(errors::allEntries().size()), int(sizeof(kPinned) / sizeof(kPinned[0])) + 1);  // + "unknown" (9000)
        for (const Pinned& p : kPinned) {
            const errors::ErrorInfo i = errors::describe(std::string(p.code));
            QVERIFY2(i.known, p.code);
            QVERIFY2(i.supportNumber == p.number, qPrintable(QStringLiteral("%1: pinned %2, table has %3").arg(QLatin1String(p.code)).arg(p.number).arg(i.supportNumber)));
        }
        QCOMPARE(errors::supportNumberText(1004), QStringLiteral("1004"));
    }

    void unknownCodeGetsTheGenericMessageAndNeverFails() {
        for (const char* c : {"nonexistent.code", "", "storage", "unknown", "STORAGE.IO", "storage.io "}) {
            const errors::ErrorInfo i = errors::describe(std::string(c));
            QVERIFY2(!i.known, c);
            QCOMPARE(i.supportNumber, 9000);
            QVERIFY(!i.title.isEmpty() && !i.hint.isEmpty());
        }
        const errors::ErrorInfo k = errors::describe(common::Error{"storage.no_space", "developer text must not leak"});
        QVERIFY(k.known);
        QCOMPARE(k.supportNumber, 1003);
        QVERIFY(!k.title.contains(QLatin1String("developer")));
        QVERIFY(!errors::hasEntry("unknown"));
    }

    void oldAppHintsThatDescribeOldBehaviourAreNotCarriedOver() {
        for (const errors::Entry& e : errors::allEntries()) {
            QVERIFY2(!e.hint.contains(QStringLiteral(".bak")), e.code.c_str());
            QVERIFY2(!e.hint.contains(QStringLiteral("الافتراضية تلقائياً")), e.code.c_str());
        }
    }

    /// Rulings 631, 651: the wrong-PIN hint names no one (the toast's line does), and no hint names the installer as «من ثبّت التطبيق»
    /// (glossary G04 retires it; the toast's line says «اتصل بمن ثبّت الجهاز.»).
    /// Rulings 753, 761-762: the entries that ask nothing of the person, and report what ends by itself or is already over, are exactly these nine,
    /// listed on purpose (a tenth is added here and in messages_ar.cpp, not by resemblance). pin_locked and pin_wrong are not in the list.
    void theEntriesThatNeedNoActionAreExactlyTheListedNine() {
        QStringList got;
        for (const errors::Entry& e : errors::allEntries()) {
            QCOMPARE(errors::describe(e.code).needsNoAction, e.needsNoAction);
            if (e.needsNoAction) got << QString::fromStdString(e.code);
        }
        got.sort();
        const QStringList want{QStringLiteral("security.pin_check_busy"), QStringLiteral("update.bad_feed"), QStringLiteral("update.bad_version"),
                               QStringLiteral("update.cancelled"), QStringLiteral("update.download_mismatch"), QStringLiteral("update.http_status"),
                               QStringLiteral("update.no_package"), QStringLiteral("update.not_newer"), QStringLiteral("update.url_refused")};
        QCOMPARE(got, want);
        // the property is not read back from the words: every hint that says «لا تحتاج إلى فعل شيء» carries it (a check on the catalogue's content,
        // not a rule the code uses; the property also covers entries whose hint words it differently)
        for (const errors::Entry& e : errors::allEntries())
            if (e.hint.contains(QStringLiteral("لا تحتاج إلى فعل شيء"))) QVERIFY2(e.needsNoAction, e.code.c_str());
        // ruling 779: "nothing to do" and "call" do not stand in one message. On 7b0c751: update.bad_version says «أو اتصل بالدعم».
        for (const errors::Entry& e : errors::allEntries()) {
            if (!e.needsNoAction) continue;
            for (const QString& call : {QStringLiteral("الدعم"), QStringLiteral("اتصل"), QStringLiteral("تواصل")}) QVERIFY2(!e.hint.contains(call), e.code.c_str());
        }
        QVERIFY(!errors::describe("security.pin_wrong").needsNoAction);
        QVERIFY(!errors::describe("security.pin_locked").needsNoAction);
    }

    /// UX-D11, ruling 812: the hint of a damaged or missing file of the app says «تثبيت» (G08; «تنصيب» is retired), the newest installer, and what is kept; it names no
    /// support (the surface draws the code and the contact line, ruling 631: one instruction in a message). The list is every entry that takes it, written out:
    /// a new one is added on purpose, after reading that it is a file of the app and not a thing the person did.
    /// Ruling 838: the support code and the contact line follow every hint on the same panel, so no hint ends by sending the person to the support
    /// («تواصل مع الدعم», «فاتصل بالدعم», «رمز الدعم»). Hints that name the support as the one who gives a file («اطلب من الدعم ...») are another thing.
    void noHintSendsToTheSupportItself() {
        for (const errors::Entry& e : errors::allEntries())
            for (const QString& tail : {QStringLiteral("تواصل مع الدعم"), QStringLiteral("بالدعم"), QStringLiteral("رمز الدعم")})
                QVERIFY2(!e.hint.contains(tail), e.code.c_str());
        QCOMPARE(errors::describe("security.unavailable").hint, QStringLiteral("لحماية الإعدادات رُفض الطلب. حاول مرة أخرى، وإن تكرّر ذلك فأعد تشغيل التطبيق."));   // M6, ruling 838: the panel's first button is «حاول مرة أخرى»
        QCOMPARE(errors::describe("storage.invalid_payload").hint, QStringLiteral("إعداداتك كما هي. حاول مرة أخرى."));
    }

    void theDamagedAppFileHintsSayHowToReinstallAndWhatIsKept() {
        for (const errors::Entry& e : errors::allEntries()) QVERIFY2(!e.hint.contains(QStringLiteral("تنصيب")), e.code.c_str());
        const QString shared = QStringLiteral("ملف من ملفات التطبيق تالف. أعد تثبيت التطبيق بأحدث ملف تثبيت. إعداداتك لا تُمحى.");
        QStringList codes{QStringLiteral("zone.no_footer"), QStringLiteral("hijri.table_corrupt"), QStringLiteral("hijri.shipped_out_of_range"),
                          QStringLiteral("hijri.shipped_duplicate"), QStringLiteral("hijri.shipped_implausible"), QStringLiteral("hijri.shipped_conflict"),
                          QStringLiteral("events.json_invalid"), QStringLiteral("events.field_invalid"), QStringLiteral("events.duplicate_id"),
                          QStringLiteral("autocontent.json_invalid"), QStringLiteral("autocontent.field_invalid"),
                          QStringLiteral("content.pack_bad_header"), QStringLiteral("content.pack_bad_index"),
                          QStringLiteral("content.pack_bad_record"), QStringLiteral("content.library_bad_data"), QStringLiteral("content.tasbih_bad")};
        for (const char* c : {"too_large", "truncated", "bad_magic", "v1_unsupported", "bad_version", "bad_counts", "leap_unsupported", "time_out_of_range", "not_ascending",
                              "bad_type_index", "bad_type", "bad_abbreviation", "bad_indicator", "bad_footer", "trailing_data"})
            codes << QStringLiteral("tzif.") + QLatin1String(c);
        for (const char* c : {"empty", "too_long", "bad_name", "bad_offset", "missing_rule", "bad_rule", "trailing_text"}) codes << QStringLiteral("posixtz.") + QLatin1String(c);
        for (const char* c : {"json", "schema", "regions", "method", "box", "priority", "fallback"}) codes << QStringLiteral("regions.") + QLatin1String(c);
        QStringList got;
        for (const errors::Entry& e : errors::allEntries())
            if (e.hint == shared) got << QString::fromStdString(e.code);
        got.sort();
        codes.sort();
        QCOMPARE(got, codes);
        for (const QString& c : codes) {
            const QString hint = errors::describe(c.toStdString()).hint;
            for (const QString& call : {QStringLiteral("الدعم"), QStringLiteral("تواصل"), QStringLiteral("اتصل")}) QVERIFY2(!hint.contains(call), qPrintable(c));
        }
        for (const char* code : {"content.pack_bad_deck", "content.deck_bad_json", "content.deck_bad_shape"})
            QCOMPARE(errors::describe(code).hint, QStringLiteral("اختر دعاءً آخر الآن. لإصلاحه أعد تثبيت التطبيق بأحدث ملف تثبيت."));
    }

    /// Ruling 858 point 2 (ruling 812's second condition, ruling 847's case): an entry raised when a shipped file could not be OPENED is not always a damaged file
    /// (a locked file is the likelier cause), so these five say that first, then restart, then reinstall if it repeats, and what is kept. No support in the hint.
    void theFilesThatCouldNotBeOpenedSayItMayBeBusyAndAskForARestartFirst() {
        const QString busy = QStringLiteral("قد يكون الملف مشغولاً. أعد تشغيل التطبيق، وإن تكرّر ذلك فأعد تثبيته بأحدث ملف تثبيت. إعداداتك لا تُمحى.");
        for (const char* code : {"zone.read_failed", "regions.read_failed", "events.read_failed", "autocontent.read_failed", "legacy_import.city_table"}) {
            const QString hint = errors::describe(code).hint;
            QCOMPARE(hint, busy);
            QVERIFY2(!hint.contains(QStringLiteral("ملف من ملفات التطبيق تالف")), code);   // not the shared «damaged file» sentence
            for (const QString& call : {QStringLiteral("الدعم"), QStringLiteral("تواصل"), QStringLiteral("اتصل"), QStringLiteral("انتظر")}) QVERIFY2(!hint.contains(call), code);
        }
    }

    void noHintNamesTheInstaller() {
        QCOMPARE(errors::describe("security.pin_wrong").hint, QStringLiteral("تأكّد من الرقم السري وحاول مرة أخرى."));
        for (const errors::Entry& e : errors::allEntries()) QVERIFY2(!e.hint.contains(QStringLiteral("من ثبّت")), e.code.c_str());
    }
};

QTEST_APPLESS_MAIN(TestErrorsCatalogue)
#include "test_errors_catalogue.moc"
