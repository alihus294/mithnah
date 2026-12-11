// The error catalogue and its completeness gate: this test reads every .h/.cpp under core/ (except core/errors, which holds the
// catalogue itself, and core/third_party), finds every string literal shaped like an error code ("area.reason"), and fails when one
// has no catalogue entry. Message quality rules (Arabic, no digits, no developer words, wall-text safe, unique support numbers) are
// checked on every entry.
//
// How a code is recognised (FAIL CLOSED: a literal is a code unless it is explicitly excused):
//   * comments are removed first; string literals (including raw strings) are read by a small lexer;
//   * a literal that is exactly "<lower_snake>.<lower_snake>" is a code. Excused: the area "mithnah" (Qt logging categories) and file
//     names (a suffix like json/log/txt) that do NOT stand on a line with Error/failure/fail/err/kErr/code in it; the three config
//     field paths location.name/lat/lng (kNotErrorCodes) and the "features." + name path prefix; and legacy-import notice constants (a line with kNotice);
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
            if (l.line.contains(QLatin1String("kNotice"))) continue;      // legacy-import notices are messages of their own, not failures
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
            {QStringLiteral("log"), 9}, {QStringLiteral("diagnostics"), 9}};
        for (const errors::Entry& e : errors::allEntries()) {
            if (e.code == "unknown") { QCOMPARE(e.supportNumber, 9000); continue; }
            const QString area = QString::fromStdString(e.code).section(QLatin1Char('.'), 0, 0);
            QVERIFY2(thousands.contains(area), qPrintable(QStringLiteral("area without an allocated range: ") + area));
            QCOMPARE(e.supportNumber / 1000, thousands.value(area));
        }
    }

    void supportNumbersAreStable() {
        // Written down on purpose: a support number is a promise to the people who read it over the phone. Changing one is a decision.
        QCOMPARE(errors::describe(std::string("storage.not_found")).supportNumber, 1001);
        QCOMPARE(errors::describe(std::string("storage.io")).supportNumber, 1004);
        QCOMPARE(errors::describe(std::string("storage.corrupt")).supportNumber, 1005);
        QCOMPARE(errors::describe(std::string("prayer.bad_location")).supportNumber, 4001);
        QCOMPARE(errors::describe(std::string("tzif.truncated")).supportNumber, 2101);
        QCOMPARE(errors::describe(std::string("regions.json")).supportNumber, 4100);
        QCOMPARE(errors::describe(std::string("events.json_invalid")).supportNumber, 5001);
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
};

QTEST_APPLESS_MAIN(TestErrorsCatalogue)
#include "test_errors_catalogue.moc"
