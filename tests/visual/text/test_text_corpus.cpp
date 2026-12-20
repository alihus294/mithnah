// Corpus test of the text renderer (work order 4-1). Offscreen, bundled fonts only (QFont::NoFontMerging, so a missing glyph shows up as
// .notdef and a system fallback as a foreign family, never silently).
//
// For every slide of every VISIBLE deck of the real pack (content::PackReader, decks the pack marks hidden are excluded: they are never
// shown), the text of the slide is laid out with the reading style at two sizes and these must hold:
//   - zero ink outside the policy line box of its line (analytic glyph-outline bounds; the raster cross-check lives in test_app_text),
//   - zero missing glyph (glyph index 0) and every glyph run in one of the two bundled families,
//   - the lines of a block tile exactly: line i occupies [i*pitch, (i+1)*pitch) (uniform per-page line pitch).
// Culprit code points of a failure are named. Nothing is whitelisted: a failure is a content or renderer defect to be fixed.
//
// Which text uses which font follows tools/content/glyph_coverage.py: every displayed deck field (title, subtitle, slide ar, heading,
// subtitle, latin) is Scheherazade New. The UI strings (shell strings, error catalogue) are Noto Naskh Arabic.
#include <QElapsedTimer>
#include <QSet>
#include <QTest>
#include <QTextStream>

#include <algorithm>
#include <map>

#include "content/pack_reader.h"
#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "shell/error_presenter.h"
#include "shell/strings_ar.h"
#include "text/line_box.h"
#include "text/text_layout.h"
#include "text/text_style.h"

using namespace mithnah;

namespace {

const QSet<QString> kBundled = {QStringLiteral("Scheherazade New"), QStringLiteral("Noto Naskh Arabic")};

struct Findings {
    int blocks = 0, lines = 0, glyphs = 0;
    int missingBlocks = 0, foreignBlocks = 0, inkOutside = 0, notTiled = 0;
    QStringList examples;   // first few, human readable
    QMap<uint, int> culprits;   // code point -> blocks it breaks
    void add(const QString& line) {
        if (examples.size() < 12) examples << line;
    }
};

QString cp(uint u) { return QStringLiteral("U+%1").arg(u, 4, 16, QLatin1Char('0')).toUpper(); }

// The code points of `text` whose single-character layout has a missing glyph.
QList<uint> missingCodePoints(const QString& text, const text::TextStyle& style) {
    QSet<uint> bad;
    for (const uint u : text.toUcs4()) {
        if (bad.contains(u)) continue;
        const QString one = QString::fromUcs4(&u, 1);
        if (one.trimmed().isEmpty() && u != 0x00A0) continue;
        const text::LaidText t = text::layoutText(QStringList{QStringLiteral("ا") + one + QStringLiteral("ا")}, style, 4000);
        if (t.stats().missing > 0) bad.insert(u);
    }
    QList<uint> out = bad.values();
    std::sort(out.begin(), out.end());
    return out;
}

// One block of text (paragraphs) through every rule.
void checkBlock(const QStringList& paragraphs, const text::TextStyle& style, double width, Findings* f, const QString& where) {
    const text::LaidText t = text::layoutText(paragraphs, style, width);
    ++f->blocks;
    f->lines += t.lineCount();
    const text::GlyphStats st = t.stats();
    f->glyphs += st.glyphs;
    if (st.missing > 0) {
        ++f->missingBlocks;
        for (const uint u : missingCodePoints(paragraphs.join(QLatin1Char('\n')), style)) {
            ++f->culprits[u];
        }
        f->add(QStringLiteral("missing glyph (%1): %2").arg(where, paragraphs.join(QLatin1Char('|')).left(60)));
    }
    for (const QString& fam : st.families) {
        if (!kBundled.contains(fam)) {
            ++f->foreignBlocks;
            f->add(QStringLiteral("foreign family '%1' (%2)").arg(fam, where));
            break;
        }
    }
    const double pitch = t.geometry().pitch;
    for (int i = 0; i < t.lineCount(); ++i) {
        const QRectF box = t.lineBox(i);
        if (std::abs(box.top() - i * pitch) > 1e-6 || std::abs(box.height() - pitch) > 1e-6) {
            ++f->notTiled;
            f->add(QStringLiteral("line box %1 not tiled (%2)").arg(i).arg(where));
        }
        const QRectF ink = t.inkBounds(i);
        if (!ink.isNull() && !box.contains(ink)) {
            ++f->inkOutside;
            f->add(QStringLiteral("ink outside the line box (%1): %2 ink [%3,%4]x[%5,%6] box [%7,%8]x[%9,%10]")
                       .arg(where, t.lineText(i).left(40)).arg(ink.left()).arg(ink.right()).arg(ink.top()).arg(ink.bottom())
                       .arg(box.left()).arg(box.right()).arg(box.top()).arg(box.bottom()));
        }
    }
}

QString culpritReport(const Findings& f) {
    QStringList out;
    for (auto it = f.culprits.begin(); it != f.culprits.end(); ++it)
        out << QStringLiteral("%1 (%2 blocks)").arg(cp(it.key())).arg(it.value());
    return out.join(QStringLiteral(", "));
}

QString summary(const Findings& f) {
    return QStringLiteral("blocks=%1 lines=%2 glyphs=%3 missing_blocks=%4 foreign_blocks=%5 ink_outside=%6 not_tiled=%7")
        .arg(f.blocks).arg(f.lines).arg(f.glyphs).arg(f.missingBlocks).arg(f.foreignBlocks).arg(f.inkOutside).arg(f.notTiled);
}

}  // namespace

class TestTextCorpus : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void everyVisibleSlideOfTheRealPackFitsItsLineBox() {
        const auto opened = content::PackReader::openFile(QStringLiteral(MITHNAH_VISUAL_PACK));
        QVERIFY2(opened.ok(), opened.ok() ? "" : opened.error().code.c_str());
        const content::PackReader& pack = opened.value();
        int decks = 0, visible = 0, hidden = 0;
        qint64 slides = 0, slidesChecked = 0;
        Findings f;
        QElapsedTimer timer;
        timer.start();
        // base sizes of the reading text on a 1080 p wall: normal x1.0 and the largest scale x1.5 (theme::textScaleFactor)
        const int sizes[] = {80, 120};
        const double blockWidth = 1700;   // content width at the 1920 design width
        QSet<QString> seenBlocks, seenLines;
        for (const content::PackRecord& rec : pack.records()) {
            ++decks;
            if (rec.hidden) {
                ++hidden;
                continue;
            }
            ++visible;
            const auto deck = pack.loadDeck(rec.id);
            QVERIFY2(deck.ok(), qPrintable(rec.id));
            const content::Deck& d = deck.value();
            slides += d.slides.size();
            for (const int px : sizes) {
                const text::TextStyle style = text::readingStyle(px);
                auto singleLines = [&](const QString& field, const QString& where) {
                    for (const QString& line : field.split(QLatin1Char('\n'))) {
                        if (line.trimmed().isEmpty()) continue;
                        const QString key = QString::number(px) + QLatin1Char('|') + line;
                        if (seenLines.contains(key)) continue;
                        seenLines.insert(key);
                        checkBlock({line}, style, blockWidth, &f, where);
                    }
                };
                singleLines(d.title, rec.id + QStringLiteral(" title"));
                singleLines(d.subtitle, rec.id + QStringLiteral(" subtitle"));
                for (int i = 0; i < d.slides.size(); ++i) {
                    const content::Slide& s = d.slides.at(i);
                    const QString where = QStringLiteral("%1 slide %2 @%3").arg(rec.id).arg(i).arg(px);
                    // the dua text is laid out as the page block it is: paragraphs of one slide, one pitch
                    const QString key = QString::number(px) + QLatin1Char('|') + s.ar;
                    if (!s.ar.trimmed().isEmpty() && !seenBlocks.contains(key)) {
                        seenBlocks.insert(key);
                        checkBlock(s.ar.split(QLatin1Char('\n'), Qt::SkipEmptyParts), style, blockWidth, &f, where);
                    }
                    singleLines(s.heading, where + QStringLiteral(" heading"));
                    singleLines(s.subtitle, where + QStringLiteral(" subtitle"));
                    singleLines(s.latin, where + QStringLiteral(" latin"));
                    if (px == sizes[0]) ++slidesChecked;
                }
            }
        }
        QTextStream(stdout) << "corpus: decks=" << decks << " visible=" << visible << " hidden=" << hidden << " slides=" << slides
                            << " slides_checked=" << slidesChecked << " sizes=80,120 width=1700 " << summary(f)
                            << " runtime_ms=" << timer.elapsed() << "\n";
        QVERIFY2(visible > 400, "the corpus is unexpectedly small");
        QCOMPARE(slidesChecked, slides);
        QVERIFY2(f.missingBlocks == 0, qPrintable(QStringLiteral("missing glyphs; culprits: %1\n%2").arg(culpritReport(f), f.examples.join('\n'))));
        QVERIFY2(f.foreignBlocks == 0, qPrintable(f.examples.join('\n')));
        QVERIFY2(f.inkOutside == 0, qPrintable(f.examples.join('\n')));
        QVERIFY2(f.notTiled == 0, qPrintable(f.examples.join('\n')));
    }

    void glyphOverhangStaysWithinTheInsetPlusTheSideRoom() {
        // The ink of a glyph can leave its advance (stacked marks at the line edge). A full-width line must still stay inside its policy box:
        // that is what kInkInsetEm is for. Measured on EVERY unique line of the visible corpus, unwrapped at 120 px, in em.
        // Lines that START with a combining mark (content defect: the mark belongs to the previous line) are measured apart: they get the
        // extra kOrphanMarkExtraEm and are listed, never altered or skipped.
        const auto opened = content::PackReader::openFile(QStringLiteral(MITHNAH_VISUAL_PACK));
        QVERIFY(opened.ok());
        const content::PackReader& pack = opened.value();
        text::TextStyle style = text::readingStyle(120);
        style.align = Qt::AlignLeft;
        const double sideEm = text::lineBoxPolicy(QStringLiteral("Scheherazade New")).sideEm;
        QSet<QString> seen;
        double worst = 0, worstOrphan = 0;
        QString worstLine;
        QStringList orphanDecks;
        int lines = 0, orphans = 0;
        for (const content::PackRecord& rec : pack.records()) {
            if (rec.hidden) continue;
            const auto deck = pack.loadDeck(rec.id);
            QVERIFY(deck.ok());
            QStringList fields{deck.value().title, deck.value().subtitle};
            for (const content::Slide& sl : deck.value().slides) fields << sl.ar << sl.heading << sl.subtitle << sl.latin;
            for (const QString& field : fields) {
                for (const QString& line : field.split(QLatin1Char('\n'))) {
                    if (line.trimmed().isEmpty() || seen.contains(line)) continue;
                    seen.insert(line);
                    const text::LaidText t = text::layoutText(QStringList{line}, style, 40000);
                    if (t.lineCount() != 1) continue;
                    const QRectF ink = t.inkBounds(0);
                    if (ink.isNull()) continue;
                    ++lines;
                    // overhang of the ink beyond the natural extent [inset, inset + lineWidth] of the line, in pixels
                    const double inset = t.lineInset(0);
                    const double over = std::max(inset - ink.left(), ink.right() - (inset + t.lineWidth(0)));
                    if (QChar(line.at(0)).category() == QChar::Mark_NonSpacing) {
                        ++orphans;
                        worstOrphan = std::max(worstOrphan, over);
                        if (!orphanDecks.contains(rec.id)) orphanDecks << rec.id;
                    } else if (over > worst) {
                        worst = over;
                        worstLine = line;
                    }
                }
            }
        }
        QTextStream(stdout) << "glyph overhang: " << lines << " unique lines; worst " << worst << " px = " << worst / 120.0 << " em (limit inset+side = "
                            << (text::kInkInsetEm + sideEm) << " em); " << orphans << " lines start with a combining mark (content defect) in decks "
                            << orphanDecks.join(',') << ", worst " << worstOrphan / 120.0 << " em (limit inset+extra+side = "
                            << (text::kInkInsetEm + text::kOrphanMarkExtraEm + sideEm) << " em)\n";
        QVERIFY2(worst / 120.0 <= text::kInkInsetEm + sideEm, qPrintable(QStringLiteral("overhang %1 em in: %2").arg(worst / 120.0).arg(worstLine.left(40))));
        QVERIFY2(worstOrphan / 120.0 <= text::kInkInsetEm + text::kOrphanMarkExtraEm + sideEm, "an orphan mark leaves the policy box");
    }

    void hiddenDecksAreExactlyTheOnesTheRendererCannotShow() {
        // The pack hides a deck with a glyph Scheherazade lacks ("missing-glyph", tools/content/autohide.py). The renderer must agree: the
        // hidden deck really has a missing glyph, which proves both the autohide rule and the detector on real data.
        const auto opened = content::PackReader::openFile(QStringLiteral(MITHNAH_VISUAL_PACK));
        QVERIFY(opened.ok());
        const content::PackReader& pack = opened.value();
        int checked = 0;
        for (const content::PackRecord& rec : pack.records()) {
            if (!rec.hidden || rec.hiddenReason != QLatin1String("missing-glyph")) continue;
            const auto deck = pack.loadDeck(rec.id);
            QVERIFY(deck.ok());
            Findings f;
            QStringList all;
            for (const content::Slide& s : deck.value().slides) all << s.ar << s.heading << s.subtitle << s.latin;
            for (const QString& s : all)
                if (!s.trimmed().isEmpty()) checkBlock(s.split(QLatin1Char('\n'), Qt::SkipEmptyParts), text::readingStyle(80), 1700, &f, rec.id);
            QVERIFY2(f.missingBlocks > 0, qPrintable(QStringLiteral("deck %1 is hidden for a missing glyph but renders fully").arg(rec.id)));
            ++checked;
        }
        QVERIFY2(checked >= 1, "no deck hidden for a missing glyph: the negative control has nothing to check");
        QTextStream(stdout) << "negative control: " << checked << " deck(s) hidden for a missing glyph really have one\n";
    }

    void shellAndCatalogueStringsRenderWithTheUiFont() {
        Findings f;
        const int sizes[] = {36, 54};
        for (const int px : sizes) {
            const text::TextStyle style = text::uiStyle(px);
            for (const QString& s : shell::strings::all()) checkBlock({s}, style, 1500, &f, QStringLiteral("shell string"));
            for (const errors::Entry& e : errors::allEntries()) {
                checkBlock({e.title}, style, 1500, &f, QString::fromStdString(e.code) + QStringLiteral(" title"));
                checkBlock({e.hint}, style, 1500, &f, QString::fromStdString(e.code) + QStringLiteral(" hint"));
                // the footer exactly as the toast builds it (D3): the support code line, then the contact line (a registered contact, and none)
                for (const QString& contact : {QStringLiteral("0770123456"), QString()}) {
                    const QString footer = shell::ErrorPresenter::specFor(e.code, -1, contact).footer;
                    checkBlock(footer.split(QLatin1Char('\n')), style, 1500, &f, QString::fromStdString(e.code) + (contact.isEmpty() ? QStringLiteral(" footer (no contact)") : QStringLiteral(" footer")));
                }
            }
        }
        QTextStream(stdout) << "ui strings (" << errors::allEntries().size() << " catalogue entries): " << summary(f) << "\n";
        QVERIFY2(f.missingBlocks == 0, qPrintable(QStringLiteral("culprits: %1\n%2").arg(culpritReport(f), f.examples.join('\n'))));
        QVERIFY2(f.foreignBlocks == 0 && f.inkOutside == 0 && f.notTiled == 0, qPrintable(f.examples.join('\n')));
        QVERIFY(f.blocks > 100);
    }

    void detectorNegativeControls() {
        // a character Scheherazade lacks (U+2735, why deck "samat" is hidden)
        Findings f;
        checkBlock({QStringLiteral("اللَّهُمَّ ✵ صَلِّ")}, text::readingStyle(80), 1700, &f, QStringLiteral("control"));
        QCOMPARE(f.missingBlocks, 1);
        QVERIFY2(f.culprits.contains(0x2735), qPrintable(culpritReport(f)));
        // a box without the tashkeel room is too small for fully voweled text: the ink check must see that
        const text::TextStyle style = text::readingStyle(80);
        const text::LaidText t = text::layoutText(QStringList{QStringLiteral("اللَّهُمَّ صَلِّ عَلَى مُحَمَّدٍ وَآلِ مُحَمَّدٍ")}, style, 1700);
        const text::LineGeometry& g = t.geometry();
        const QRectF nativeOnly(0, 0, 1700, g.ascent + g.descent);
        QVERIFY2(!nativeOnly.contains(t.inkBounds(0)), "voweled text fits the native box: the control proves nothing");
        QVERIFY(t.lineBox(0).contains(t.inkBounds(0)));
    }
};

QTEST_MAIN(TestTextCorpus)
#include "test_text_corpus.moc"
