// core/common/wall_text (Phase 3 ruling 13). The C++ rule must be the protocol's rule:
//   1. every code point U+0000..U+10FFFF gets the verdict of remote/protocol/wall-text-ranges.json, the table the schema's
//      $defs/WallText pattern is generated from (tools/protocol/validate.mjs sweeps the schema pattern the same way);
//   2. every WallText field of every protocol example file (remote/protocol/examples/{valid,invalid}) gets the verdict the schema
//      gives it: accepted in a valid example, refused where an invalid example expects the WallText "pattern" error;
//   3. UTF-16 handling: surrogate pairs decode, lone surrogates are refused.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <utility>
#include <vector>

#include "common/wall_text.h"

using namespace mithnah;

namespace {

const QString kProto = QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol");

struct Table {
    QString version;
    std::vector<std::pair<char32_t, char32_t>> allowed, visible;
};

bool parseRanges(const QJsonArray& a, std::vector<std::pair<char32_t, char32_t>>& out) {
    for (const QJsonValue& v : a) {
        const QStringList p = v.toString().split(QLatin1Char('-'));
        bool ok1 = false, ok2 = true;
        const uint lo = p.value(0).toUInt(&ok1, 16);
        const uint hi = p.size() > 1 ? p.value(1).toUInt(&ok2, 16) : lo;
        if (!ok1 || !ok2 || p.size() > 2 || hi < lo) return false;
        out.emplace_back(char32_t(lo), char32_t(hi));
    }
    return !out.empty();
}

QString fromCodePoint(char32_t cp) {
    if (cp >= 0x10000) {
        const char32_t v = cp - 0x10000;
        return QString(QChar(char16_t(0xD800 + (v >> 10)))) + QChar(char16_t(0xDC00 + (v & 0x3FF)));
    }
    return QString(QChar(char16_t(cp)));  // also a lone surrogate for U+D800..U+DFFF
}

/// The WallText fields of a message (README 2.1), as JSON Pointers; `orEmpty` for WallTextOrEmpty.
struct Field {
    QString pointer;
    bool orEmpty;
};
std::vector<Field> wallTextFields(const QString& type) {
    if (type == QLatin1String("auth.pair") || type == QLatin1String("auth.ok") || type == QLatin1String("auth.paired"))
        return {{QStringLiteral("/payload/deviceName"), false}};
    if (type == QLatin1String("announcement.set")) return {{QStringLiteral("/payload/text"), true}};
    if (type == QLatin1String("library.search") || type == QLatin1String("location.searchCities"))
        return {{QStringLiteral("/payload/query"), false}};
    if (type == QLatin1String("location.setCoords")) return {{QStringLiteral("/payload/nameAr"), false}};
    if (type == QLatin1String("state.dashboard") || type == QLatin1String("state.snapshot"))
        return {{QStringLiteral("/payload/dashboard/announcement/text"), true}};
    return {};
}

QJsonValue at(const QJsonObject& root, const QString& pointer) {
    QJsonValue v = root;
    for (const QString& key : pointer.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (!v.isObject()) return QJsonValue(QJsonValue::Undefined);
        v = v.toObject().value(key);
    }
    return v;
}

}  // namespace

class TestWallText : public QObject {
    Q_OBJECT
private slots:
    void everyCodePointMatchesTheProtocolTable() {
        QFile f(kProto + QStringLiteral("/wall-text-ranges.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        Table t;
        t.version = o.value(QStringLiteral("unicodeVersion")).toString();
        QVERIFY(parseRanges(o.value(QStringLiteral("allowed")).toArray(), t.allowed));
        QVERIFY(parseRanges(o.value(QStringLiteral("visible")).toArray(), t.visible));
        QCOMPARE(QString::fromLatin1(common::wallTextUnicodeVersion()), t.version);
        std::size_t ai = 0, vi = 0;
        long allowedCount = 0, visibleCount = 0;
        for (char32_t cp = 0; cp <= 0x10FFFF; ++cp) {
            while (ai < t.allowed.size() && t.allowed[ai].second < cp) ++ai;
            while (vi < t.visible.size() && t.visible[vi].second < cp) ++vi;
            const bool a = ai < t.allowed.size() && t.allowed[ai].first <= cp;
            const bool v = vi < t.visible.size() && t.visible[vi].first <= cp;
            if (common::isWallTextAllowed(cp) != a || common::isWallTextVisible(cp) != v)
                QFAIL(qPrintable(QStringLiteral("U+%1: C++ disagrees with wall-text-ranges.json").arg(uint(cp), 4, 16, QLatin1Char('0'))));
            // the string API agrees with the per-code-point API: alone = visible, after a letter = allowed
            if (cp % 7 == 0 || (cp >= 0xD7F0 && cp <= 0xE010) || cp >= 0x10FFF0) {
                QCOMPARE(common::isWallText(fromCodePoint(cp)), v);
                QCOMPARE(common::isWallText(QStringLiteral("ب") + fromCodePoint(cp)), a);
            }
            allowedCount += a;
            visibleCount += v;
        }
        qInfo("wall text: Unicode %s, allowed=%ld visible=%ld code points", qPrintable(t.version), allowedCount, visibleCount);
        QVERIFY(allowedCount > 150000 && visibleCount > 140000);
    }

    void utf16AndTheRule() {
        QVERIFY(common::isWallText(QStringLiteral("مسجد")));
        QVERIFY(common::isWallText(QStringLiteral("مسجد \U0001F54C")));     // pair after a letter
        QVERIFY(!common::isWallText(QStringLiteral("\U0001F54C")));                            // emoji alone: no letter or number
        QVERIFY(common::isWallText(QStringLiteral("٣")));                                // Arabic-Indic digit three
        QVERIFY(common::isWallText(QStringLiteral("می‌شود")));  // ZWNJ inside a Persian word
        QVERIFY(common::isWallText(QStringLiteral("ا ب")));                    // NBSP: a plain space (Zs)
        QVERIFY(!common::isWallText(QStringLiteral("  　")));
        QVERIFY(!common::isWallText(QString()));
        QVERIFY(common::isWallTextOrEmpty(QString()));
        QVERIFY(!common::isWallTextOrEmpty(QStringLiteral(" ")));
        const QChar hi(char16_t(0xD83D)), lo(char16_t(0xDD4C));
        QVERIFY(!common::isWallText(QStringLiteral("ب") + hi));                  // lone high surrogate at the end
        QVERIFY(!common::isWallText(QStringLiteral("ب") + lo));                  // lone low surrogate
        QVERIFY(!common::isWallText(QStringLiteral("ب") + hi + QStringLiteral("ب")));
        QVERIFY(!common::isWallText(QStringLiteral("ب") + lo + hi));             // reversed pair
        QVERIFY(common::isWallText(QStringLiteral("ب") + hi + lo));
        for (const char32_t bad : {0x206AU, 0x206CU, 0x206FU, 0xFFF9U, 0xFFFBU, 0xFDD0U, 0xFFFEU, 0x1FFFFU, 0x10FFFFU, 0x200BU, 0x00ADU,
                                   0x06DDU, 0x0600U, 0x2028U, 0x202EU, 0x2066U, 0x061CU, 0x200EU, 0xE0041U, 0xE000U, 0x3164U, 0x115FU,
                                   0x1160U, 0xFFA0U, 0x2800U, 0x0000U, 0x007FU, 0x0085U})
            QVERIFY2(!common::isWallTextAllowed(bad), qPrintable(QString::number(uint(bad), 16)));
        for (const char32_t ok : {0x0020U, 0x00A0U, 0x3000U, 0x200CU, 0x200DU, 0x0651U, 0xFE0FU, 0xFFFCU, 0x1F54CU})
            QVERIFY2(common::isWallTextAllowed(ok) && !common::isWallTextVisible(ok), qPrintable(QString::number(uint(ok), 16)));
    }

    // The same example files tools/protocol/validate.mjs checks against the schema.
    void protocolExamples() {
        long accepted = 0, refused = 0, notAsserted = 0, files = 0;
        for (const QString& kind : {QStringLiteral("valid"), QStringLiteral("invalid")}) {
            const QDir dir(kProto + QStringLiteral("/examples/") + kind);
            const QStringList names = dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
            QVERIFY(!names.isEmpty());
            for (const QString& name : names) {
                QFile f(dir.filePath(name));
                QVERIFY(f.open(QIODevice::ReadOnly));
                const QJsonObject ex = QJsonDocument::fromJson(f.readAll()).object();
                QVERIFY2(!ex.isEmpty(), qPrintable(name));
                ++files;
                if (ex.contains(QStringLiteral("raw"))) continue;  // duplicate-key frames: refused as bad_json before any field
                const QJsonObject msg = ex.value(QStringLiteral("message")).toObject();
                const QJsonArray expect = ex.value(QStringLiteral("expect")).toArray();
                for (const Field& fld : wallTextFields(msg.value(QStringLiteral("type")).toString())) {
                    const QJsonValue v = at(msg, fld.pointer);
                    if (!v.isString()) continue;
                    const QString s = v.toString();
                    const bool cpp = fld.orEmpty ? common::isWallTextOrEmpty(s) : common::isWallText(s);
                    bool patternExpected = false;
                    for (const QJsonValue& e : expect) {
                        const QJsonObject eo = e.toObject();
                        patternExpected = patternExpected || (eo.value(QStringLiteral("keyword")).toString() == QLatin1String("pattern") &&
                                                              eo.value(QStringLiteral("instancePath")).toString() == fld.pointer);
                    }
                    const QString where = kind + QLatin1Char('/') + name + QLatin1Char(' ') + fld.pointer;
                    if (kind == QLatin1String("valid")) {
                        QVERIFY2(cpp, qPrintable(where + QStringLiteral(": schema accepts, C++ refuses")));
                        ++accepted;
                    } else if (patternExpected) {
                        QVERIFY2(!cpp, qPrintable(where + QStringLiteral(": schema refuses (pattern), C++ accepts")));
                        ++refused;
                    } else {
                        ++notAsserted;  // invalid for another reason (length, missing field ...)
                    }
                }
            }
        }
        qInfo("wall text examples: files=%ld accepted=%ld refused=%ld other-invalid=%ld", files, accepted, refused, notAsserted);
        // Counts as of Phase 3 (F2-core): a lower number means example files stopped being read.
        QVERIFY(files >= 181);
        QVERIFY(refused >= 55);
        QVERIFY(accepted >= 15);
    }
};

QTEST_APPLESS_MAIN(TestWallText)
#include "test_common_wall_text.moc"
