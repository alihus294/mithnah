#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>

#include "fonts/font_set.h"
#include "text/arabic_digits.h"
#include "text/fit.h"
#include "text/ink.h"
#include "text/text_layout.h"
#include "theme/tokens.h"

using namespace mithnah;
using namespace mithnah::text;

namespace {

QStringList spikeStrings() {
    QStringList out;
    for (const char* name : {"strings.json", "heldout_strings.json"}) {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/spikes/arabic/") + QLatin1String(name));
        if (!f.open(QIODevice::ReadOnly)) return {};
        for (const QJsonValue v : QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("strings")).toArray())
            out << v.toObject().value(QStringLiteral("text")).toString();
    }
    return out;
}

/// The rows of one group ("freeText" or "contact") of tests/data/phone_number_vectors.json: the cases of the phone-number helper, shared with
/// the phone page's test (rulings 629, 630).
QJsonArray phoneVectors(const char* group) {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/data/phone_number_vectors.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String(group)).toArray();
}

}  // namespace

class TestText : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void arabicIndicDigits() {
        QCOMPARE(toArabicIndic(QStringLiteral("12:05")), QStringLiteral("١٢:٠٥"));
        QCOMPARE(toArabicIndic(QStringLiteral("abc")), QStringLiteral("abc"));
        QCOMPARE(arabicIndicNumber(0), QStringLiteral("٠"));
        QCOMPARE(arabicIndicNumber(-47), QStringLiteral("-٤٧"));
        QCOMPARE(arabicIndicPadded(5, 2), QStringLiteral("٠٥"));
        QCOMPARE(arabicIndicPadded(123, 2), QStringLiteral("١٢٣"));
        QCOMPARE(ltrIsolate(QStringLiteral("1004")).size(), 6);
    }

    /// The typed support contact: digits in the wall's script, each run that is more than one unbroken group forced left to right (U+202D ..
    /// U+202C) inside an LTR isolate, so a space or a hyphen between two groups cannot swap them; a single group stays bare (UAX 9 N1; the expected strings were produced by a Python model of the helper and checked with libfribidi when the rows were written).
    void typedNumberIsolateForcesEachMultiGroupRun_data() {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("expected");
        QTest::newRow("unspaced") << QStringLiteral("0551234567") << QStringLiteral("\u2066٠٥٥١٢٣٤٥٦٧\u2069");
        QTest::newRow("spaced") << QStringLiteral("055 123 4567") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c\u2069");
        QTest::newRow("dashed") << QStringLiteral("055-123-4567") << QStringLiteral("\u2066\u202d٠٥٥-١٢٣-٤٥٦٧\u202c\u2069");
        QTest::newRow("plus966Spaced") << QStringLiteral("+966 55 123 4567") << QStringLiteral("\u2066\u202d+٩٦٦ ٥٥ ١٢٣ ٤٥٦٧\u202c\u2069");
        QTest::newRow("plus966Unspaced") << QStringLiteral("+966551234567") << QStringLiteral("\u2066\u202d+٩٦٦٥٥١٢٣٤٥٦٧\u202c\u2069");
        QTest::newRow("brackets") << QStringLiteral("(011) 123-4567") << QStringLiteral("\u2066\u202d(٠١١) ١٢٣-٤٥٦٧\u202c\u2069");
        QTest::newRow("nameThenSpacedNumber") << QStringLiteral("أبو أحمد 055 123 4567") << QStringLiteral("\u2066أبو أحمد \u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c\u2069");
        QTest::newRow("spacedNumberThenName") << QStringLiteral("055 123 4567 أبو أحمد") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c أبو أحمد\u2069");
        QTest::newRow("singleGroupBetweenWords") << QStringLiteral("مكتب 14 الدعم") << QStringLiteral("\u2066مكتب ١٤ الدعم\u2069");
        QTest::newRow("twoNumbersJoinedByArabicComma") << QStringLiteral("055 123 4567، 050 111 2222") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c، \u202d٠٥٠ ١١١ ٢٢٢٢\u202c\u2069");
        QTest::newRow("twoNumbersWithSlash") << QStringLiteral("055 123 4567 / 050 111 2222") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧ / ٠٥٠ ١١١ ٢٢٢٢\u202c\u2069");
        QTest::newRow("twoNumbersWithWord") << QStringLiteral("055 123 4567 أو 050 111 2222") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c أو \u202d٠٥٠ ١١١ ٢٢٢٢\u202c\u2069");
        QTest::newRow("trailingFullStop") << QStringLiteral("055 123 4567.") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c.\u2069");
        QTest::newRow("persianDigitsAfterName") << QStringLiteral("أبو أحمد ۰۵۵ ۱۲۳ ۴۵۶۷") << QStringLiteral("\u2066أبو أحمد \u202d۰۵۵ ۱۲۳ ۴۵۶۷\u202c\u2069");
        QTest::newRow("digitInsideName") << QStringLiteral("مكتب5") << QStringLiteral("\u2066مكتب٥\u2069");
        QTest::newRow("latinName") << QStringLiteral("Ali 055 123 4567") << QStringLiteral("\u2066Ali \u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c\u2069");
        QTest::newRow("arabicIndicInput") << QStringLiteral("٠٥٥ ١٢٣ ٤٥٦٧") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c\u2069");
        QTest::newRow("trailingSpaceIsTrimmed") << QStringLiteral("  055 123  ") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣\u202c\u2069");
        QTest::newRow("colonAfterWord") << QStringLiteral("المكتب: 055 123") << QStringLiteral("\u2066المكتب: \u202d٠٥٥ ١٢٣\u202c\u2069");
        QTest::newRow("openBracketOnly") << QStringLiteral("(055 123") << QStringLiteral("\u2066\u202d(٠٥٥ ١٢٣\u202c\u2069");
        QTest::newRow("closeBracketAfterLastDigit") << QStringLiteral("(055)") << QStringLiteral("\u2066\u202d(٠٥٥\u202c)\u2069");
        QTest::newRow("noDigits") << QStringLiteral("مكتب الدعم") << QStringLiteral("\u2066مكتب الدعم\u2069");
        QTest::newRow("empty") << QStringLiteral("") << QStringLiteral("");
        QTest::newRow("blank") << QStringLiteral("   ") << QStringLiteral("");
        QTest::newRow("isolateControlsDropped") << QStringLiteral("055\u2069 123\u202e 4567") << QStringLiteral("\u2066\u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c\u2069");
    }
    void typedNumberIsolateForcesEachMultiGroupRun() {
        QFETCH(QString, typed);
        QFETCH(QString, expected);
        QCOMPARE(typedNumberIsolate(typed), expected);
    }

    /// No ASCII digit survives, and the controls come in pairs: every U+202D is closed by a U+202C before the isolate ends.
    void typedNumberIsolateKeepsItsControlsBalanced() {
        for (const QString& typed : {QStringLiteral("055 123 4567"), QStringLiteral("+966 55 123 4567 أو (011) 123-4567"), QStringLiteral("مكتب5"), QStringLiteral("a1b2")}) {
            const QString s = typedNumberIsolate(typed);
            QCOMPARE(s.count(QChar(0x202D)), s.count(QChar(0x202C)));
            QCOMPARE(s.count(QChar(0x2066)), 1);
            QCOMPARE(s.count(QChar(0x2069)), 1);
            QVERIFY(s.startsWith(QChar(0x2066)) && s.endsWith(QChar(0x2069)));
            for (const QChar c : s) QVERIFY2(!(c.unicode() >= '0' && c.unicode() <= '9'), qPrintable(s));
            // the text between the controls is the typed text in the wall's digits, nothing added or lost
            QString plain = s;
            for (const ushort u : {0x2066, 0x2069, 0x202D, 0x202C}) plain.remove(QChar(u));
            QCOMPARE(plain, toArabicIndic(typed));
        }
    }

    /// Ruling 629: free text keeps the typed order of a telephone number and changes nothing else. The rows are the shared vectors (phones,
    /// dates, lists, years, ranges, the ambiguous ones); a row with no number must come back byte for byte.
    void keepPhoneNumbersFollowsTheSharedVectors_data() {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("output");
        QTest::addColumn<bool>("hasPhone");
        const QJsonArray rows = phoneVectors("freeText");
        QVERIFY2(rows.size() >= 30, "tests/data/phone_number_vectors.json is missing or short");
        for (const QJsonValue v : rows) {
            const QJsonObject o = v.toObject();
            QTest::newRow(qPrintable(o.value(QStringLiteral("name")).toString()))
                << o.value(QStringLiteral("input")).toString() << o.value(QStringLiteral("output")).toString() << !o.value(QStringLiteral("phones")).toArray().isEmpty();
        }
    }
    void keepPhoneNumbersFollowsTheSharedVectors() {
        QFETCH(QString, input);
        QFETCH(QString, output);
        QFETCH(bool, hasPhone);
        QCOMPARE(keepPhoneNumbers(input), output);
        if (!hasPhone) QCOMPARE(keepPhoneNumbers(input).toUtf8(), input.toUtf8());   // byte for byte
    }

    void policyTableEqualsTheEvidenceFile() {
        QFile f(QStringLiteral(MITHNAH_LINE_BOX_POLICY));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject fonts = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("fonts")).toObject();
        const QJsonObject sch = fonts.value(QStringLiteral("ScheherazadeNew-Regular")).toObject();
        const QJsonObject noto = fonts.value(QStringLiteral("NotoNaskhArabic-Regular")).toObject();
        const LineBoxPolicy a = lineBoxPolicy(QString::fromLatin1(theme::kReadingFamily));
        QCOMPARE(a.topEm, sch.value(QStringLiteral("top_em")).toDouble());
        QCOMPARE(a.bottomEm, sch.value(QStringLiteral("bottom_em")).toDouble());
        QCOMPARE(a.sideEm, sch.value(QStringLiteral("side_em")).toDouble());
        const LineBoxPolicy b = lineBoxPolicy(QString::fromLatin1(theme::kUiFamily));
        QCOMPARE(b.topEm, noto.value(QStringLiteral("top_em")).toDouble());
        QCOMPARE(b.bottomEm, noto.value(QStringLiteral("bottom_em")).toDouble());
        // an unknown family gets the most generous policy (Amiri's), never less than a bundled one
        const LineBoxPolicy u = lineBoxPolicy(QStringLiteral("Whatever"));
        QVERIFY(u.topEm >= a.topEm && u.bottomEm >= a.bottomEm);
    }

    void pitchIsOneNumberPerFontAndSize() {
        const TextStyle s = readingStyle(96);
        const LaidText a = layoutText(QStringLiteral("بِسْمِ اللَّهِ"), s, 1700);
        const LaidText b = layoutText(QStringLiteral("قُلْ هُوَ اللَّهُ أَحَدٌ\nاللَّهُ الصَّمَدُ\nلَمْ يَلِدْ وَلَمْ يُولَدْ"), s, 1700);
        QCOMPARE(a.lineCount(), 1);
        QCOMPARE(b.lineCount(), 3);
        QCOMPARE(a.geometry().pitch, b.geometry().pitch);
        QCOMPARE(a.height(), a.geometry().pitch);
        QCOMPARE(b.height(), 3 * a.geometry().pitch);
        QCOMPARE(std::floor(a.geometry().pitch), a.geometry().pitch);  // whole pixels
        // line boxes tile the block with no gap and no overlap
        QCOMPARE(b.lineBox(1).top(), b.lineBox(0).bottom());
        QCOMPARE(b.lineBox(2).top(), b.lineBox(1).bottom());
        // empty paragraphs take no slot
        QCOMPARE(layoutText(QStringLiteral("أ\n\nب"), s, 1700).lineCount(), 2);
    }

    void wrapsAtTheBlockWidthAndTruncates() {
        const TextStyle s = readingStyle(96);
        const QString long_ = QStringLiteral("اللَّهُمَّ صَلِّ عَلَى مُحَمَّدٍ وَآلِ مُحَمَّدٍ وَعَجِّلْ فَرَجَهُمْ وَالْعَنْ أَعْدَاءَهُمْ مِنَ الْأَوَّلِينَ وَالْآخِرِينَ");
        const LaidText wide = layoutText(long_, s, 4000);
        const LaidText narrow = layoutText(long_, s, 900);
        QVERIFY(narrow.lineCount() > wide.lineCount());
        for (int i = 0; i < narrow.lineCount(); ++i) QVERIFY(narrow.lineWidth(i) <= 900.5);
        const LaidText cut = layoutText(long_, s, 900, 2);
        QCOMPARE(cut.lineCount(), 2);
        QVERIFY(cut.truncated());
        QVERIFY(!layoutText(long_, s, 4000, 5).truncated());
    }

    void alignmentIsPhysical() {
        TextStyle s = readingStyle(80);
        const QString t = QStringLiteral("بِسْمِ اللَّهِ");
        s.align = Qt::AlignHCenter;
        const LaidText c = layoutText(t, s, 1000);
        s.align = Qt::AlignRight;
        const LaidText r = layoutText(t, s, 1000);
        s.align = Qt::AlignLeft;
        const LaidText l = layoutText(t, s, 1000);
        const QRectF ci = c.inkBounds(0), ri = r.inkBounds(0), li = l.inkBounds(0);
        QVERIFY(qAbs((ci.left() + ci.right()) / 2 - 500) < 60);
        QVERIFY2(ri.right() > 900 && ri.right() <= 1000.5, qPrintable(QString::number(ri.right())));
        QVERIFY2(li.left() >= -1 && li.left() < 60, qPrintable(QString::number(li.left())));
    }

    void inkMatchesRasterAndStaysInsideTheLineBox_data() {
        QTest::addColumn<QString>("family");
        QTest::newRow("reading") << QString::fromLatin1(theme::kReadingFamily);
        QTest::newRow("ui") << QString::fromLatin1(theme::kUiFamily);
    }
    void inkMatchesRasterAndStaysInsideTheLineBox() {
        QFETCH(QString, family);
        const QStringList strings = spikeStrings();
        QVERIFY2(strings.size() >= 100, "spike strings not found");
        TextStyle s;
        s.family = family;
        s.pixelSize = 102;  // the wall's dua size in the Phase 0a held-out run
        int lines = 0, rasterChecked = 0, outside = 0;
        double closestTop = 1e9, closestBottom = 1e9;  // smallest distance between the ink and the box edge (>= 0: inside)
        for (int n = 0; n < strings.size(); ++n) {
            const LaidText t = layoutText(strings[n], s, 1900);
            for (int i = 0; i < t.lineCount(); ++i) {
                ++lines;
                const QRectF ink = t.inkBounds(i), box = t.lineBox(i);
                if (!ink.isNull() && !box.contains(ink)) {
                    ++outside;
                    qWarning("ink outside box: string %d line %d ink=%s box=%s", n, i, qPrintable(QString::number(ink.top())),
                             qPrintable(QString::number(box.top())));
                }
                if (!ink.isNull()) {
                    closestTop = std::min(closestTop, ink.top() - box.top());
                    closestBottom = std::min(closestBottom, box.bottom() - ink.bottom());
                }
                QCOMPARE(t.stats(i).missing, 0);
                if (n % 3 == 0) {  // cross-check the analytic bounds with real pixels
                    const QRect px = rasterInk(t, i, 40);
                    ++rasterChecked;
                    QVERIFY2(box.adjusted(-1, -1, 1, 1).contains(QRectF(px)), qPrintable(QStringLiteral("raster ink outside box, string %1 line %2").arg(n).arg(i)));
                    if (!ink.isNull()) {
                        QVERIFY2(!px.isNull(), "analytic ink but no pixels");
                        // the outline box encloses the antialiased pixels, within a pixel or two of rounding
                        QVERIFY2(QRectF(px).adjusted(2, 2, -2, -2).intersected(ink.adjusted(-3, -3, 3, 3)) == QRectF(px).adjusted(2, 2, -2, -2),
                                 qPrintable(QStringLiteral("analytic ink does not enclose raster ink, string %1 line %2: raster x[%3,%4] y[%5,%6], analytic x[%7,%8] y[%9,%10]")
                                                .arg(n).arg(i).arg(px.left()).arg(px.right()).arg(px.top()).arg(px.bottom())
                                                .arg(ink.left()).arg(ink.right()).arg(ink.top()).arg(ink.bottom())));
                    }
                }
            }
        }
        qInfo("%s: %d lines, %d raster-checked; closest ink to the box top %.1f px, to the box bottom %.1f px",
              qPrintable(family), lines, rasterChecked, closestTop, closestBottom);
        QCOMPARE(outside, 0);
    }

    void aTooSmallBoxIsDetected() {
        // negative control: the same strings against a box with no extra room must show ink outside it, else the check above proves nothing
        TextStyle s = readingStyle(102);
        int outside = 0;
        for (const QString& str : spikeStrings()) {
            const LaidText t = layoutText(str, s, 1900);
            for (int i = 0; i < t.lineCount(); ++i) {
                const QRectF ink = t.inkBounds(i);
                const LineGeometry& g = t.geometry();
                QRectF nativeBox(-g.side, i * g.pitch + g.extraTop, 1900 + 2 * g.side, g.ascent + g.descent);
                if (!ink.isNull() && !nativeBox.contains(ink)) ++outside;
            }
        }
        QVERIFY2(outside > 10, qPrintable(QString::number(outside)));
    }

    void missingGlyphAndForeignFontAreDetected() {
        TextStyle s = readingStyle(80);
        const LaidText ok = layoutText(QStringLiteral("بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ"), s, 1500);
        QCOMPARE(ok.stats().missing, 0);
        QCOMPARE(ok.stats().families, QSet<QString>{QString::fromLatin1(theme::kReadingFamily)});
        // U+2735 is not in Scheherazade New (deck samat; phase 4-6 ruling 13): with font merging off Qt must show .notdef, not a system glyph
        const LaidText bad = layoutText(QStringLiteral("✵ وَأَنْتَ"), s, 1500);
        QVERIFY2(bad.stats().missing > 0, "the missing glyph went unnoticed");
        QVERIFY2(bad.stats().families == QSet<QString>{QString::fromLatin1(theme::kReadingFamily)}, "a system font was used for a glyph the bundled font lacks");
    }

    void fitToBoxIsMonotoneAndHonest() {
        TextStyle s = uiStyle(40);
        const QString name = QStringLiteral("مسجد الإمام الحسين عليه السلام");
        const FitResult wide = fitToBox(name, s, QSizeF(1600, 200), 20, 200, 1);
        const FitResult narrow = fitToBox(name, s, QSizeF(600, 200), 20, 200, 1);
        QVERIFY(wide.fits && narrow.fits);
        QVERIFY(wide.pixelSize >= narrow.pixelSize);
        QCOMPARE(narrow.lines, 1);
        // the chosen size really fits and one more does not
        s.pixelSize = narrow.pixelSize;
        const LaidText t = layoutText(name, s, 600);
        QCOMPARE(t.lineCount(), 1);
        QVERIFY(t.lineWidth(0) <= 600.5);
        s.pixelSize = narrow.pixelSize + 1;
        const LaidText t2 = layoutText(name, s, 600);
        QVERIFY(t2.lineCount() > 1 || t2.lineWidth(0) > 600.5 || narrow.pixelSize + 1 > 200 || t2.height() > 200);
        // nothing fits a 5 px box
        const FitResult none = fitToBox(name, s, QSizeF(600, 5), 20, 200, 1);
        QVERIFY(!none.fits);
        QCOMPARE(none.pixelSize, 20);
    }

    void insetKeepsFullWidthInkInsideAndOrphanMarksGetMore() {
        const text::TextStyle style = text::readingStyle(120);
        const QString plain = QStringLiteral("بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ");
        const text::LaidText a = text::layoutText(plain, style, 900);
        const double px = 120;
        QCOMPARE(a.lineInset(0), text::kInkInsetEm * px);
        // lines wrap inside [inset, width - inset]: no line is wider than that
        for (int i = 0; i < a.lineCount(); ++i) QVERIFY(a.lineWidth(i) <= 900 - 2 * a.lineInset(i) + 0.01);
        // a paragraph that starts with a combining mark (orphan, the content defect of the real pack) gets the extra inset
        const text::LaidText o = text::layoutText(QStringLiteral("\u0650 ") + plain, style, 900);
        QCOMPARE(o.lineInset(0), (text::kInkInsetEm + text::kOrphanMarkExtraEm) * px);
        QVERIFY(o.lineBox(0).contains(o.inkBounds(0)));
        // later paragraphs of the same block are judged on their own
        const text::LaidText two = text::layoutText(QStringList{plain, QStringLiteral("\u064E ") + plain}, style, 900);
        QCOMPARE(two.lineInset(0), text::kInkInsetEm * px);
        QCOMPARE(two.lineInset(two.lineCount() - 1), (text::kInkInsetEm + text::kOrphanMarkExtraEm) * px);
    }

    void paintDrawsPixels() {
        TextStyle s = readingStyle(90);
        const LaidText t = layoutText(QStringLiteral("بِسْمِ اللَّهِ"), s, 800);
        QImage img(900, int(t.height()) + 20, QImage::Format_ARGB32);
        img.fill(Qt::black);
        {
            QPainter p(&img);
            t.paint(&p, QPointF(50, 10));
        }
        bool lit = false;
        for (int y = 0; y < img.height() && !lit; ++y)
            for (int x = 0; x < img.width(); ++x)
                if (qRed(img.pixel(x, y)) > 128) { lit = true; break; }
        QVERIFY(lit);
    }
};

QTEST_MAIN(TestText)
#include "test_app_text.moc"
