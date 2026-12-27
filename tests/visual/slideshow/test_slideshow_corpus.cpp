// The paginator over every visible deck of the real pack (work order 4-3), at several window sizes, text sizes and font scales.
// Per page: the lines are exactly what the overlay draws (laid out again at the same width they are exactly that many lines, none cut), their
// ink stays in the stage and two neighbouring lines share no pixel (painted where the overlay paints them, at the three text sizes of the
// setting), the phone is sent the page's heading and lines letter for letter (ruling 901), every glyph exists, every word of a deck comes once and in its order, the same input gives the same pages.
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTest>

#include "content/pack_reader.h"
#include "fonts/font_set.h"
#include "remote/server/schema_validator.h"
#include "remote/server/wire.h"
#include "slideshow/reading_layout.h"
#include "slideshow/text_paginator.h"
#include "text/fit.h"
#include "text/text_layout.h"
#include "theme/tokens.h"

using namespace mithnah;
using slideshow::Page;
using slideshow::ReadingGeometry;

namespace {
struct Combo {
    QSize window;
    double textScale;
    double fontScale;
    bool fullCorpus;
};

struct Totals {
    int decks = 0, pages = 0, textPages = 0, otherPages = 0, relayoutMismatch = 0, truncated = 0, overHeight = 0, missingGlyphs = 0, foreignFamily = 0;
    int unfitOther = 0, touching = 0, outsideStage = 0, wordsLost = 0, textLost = 0, unstable = 0, emptyPages = 0, orderBroken = 0, tooManyLines = 0, notOnThePhone = 0;
    int minOtherPx = 100000;
    int maxPagesInDeck = 0;
    QString firstProblem;
    void problem(const QString& s) {
        if (firstProblem.isEmpty()) firstProblem = s;
    }
};

QString stripped(QString s) {
    s.remove(QLatin1Char(' '));
    s.remove(QLatin1Char('\n'));
    return s;
}

bool inWord(QChar c) { return c.isLetter() || c.isMark(); }

/// Walks `source` with the lines that are shown: every line is the next piece of it, only white space lies between two lines, and nothing is left
/// at the end. With `wholeWords`, no line begins inside a word either.
bool readsInOrder(const QString& source, const QStringList& lines, bool wholeWords) {
    int pos = 0;
    auto skipSpace = [&] {
        while (pos < source.size() && source.at(pos).isSpace()) ++pos;
    };
    for (const QString& line : lines) {
        const QString t = line.trimmed();
        if (t.isEmpty()) continue;
        skipSpace();
        if (source.mid(pos, t.size()) != t) return false;
        if (wholeWords && pos > 0 && inWord(source.at(pos - 1)) && inWord(t.at(0))) return false;
        pos += t.size();
    }
    skipSpace();
    return pos == source.size();
}

/// What a phone reads of the page after the trip through JSON is the page itself, and the protocol's schema accepts it.
bool onThePhone(const Page& page) {
    const QJsonValue sent = remote::pageTextJson(page);
    if (!sent.isObject() || remote::SchemaValidator::builtIn().check(QStringLiteral("PageText"), sent)) return false;
    const QJsonObject got = QJsonDocument::fromJson(QJsonDocument(sent.toObject()).toJson(QJsonDocument::Compact)).object();
    QStringList lines;
    for (const QJsonValue& line : got.value(QStringLiteral("lines")).toArray()) lines << line.toString();
    const bool title = page.kind == QLatin1String("title");
    return got.value(QStringLiteral("heading")).toString() == page.heading && lines == page.lines &&
           got.value(QStringLiteral("subtitle")).toString() == (title ? page.subtitle : QString()) && got.value(QStringLiteral("latin")).toString() == (title ? page.latin : QString());
}

/// The ink of line `line` in window coordinates, where the overlay paints it.
QRectF inkOf(const ReadingGeometry& g, const text::LaidText& page, int line) {
    const QRectF ink = page.inkBounds(line);
    return ink.isEmpty() ? QRectF() : ink.translated(slideshow::lineOrigin(g, page, line));
}

/// Does a pixel belong to line `line` and to the next one too? Only the band both reach is painted.
bool linesTouch(const ReadingGeometry& g, const text::LaidText& page, int line) {
    const QRect band = (inkOf(g, page, line).adjusted(-2, -2, 2, 2) & inkOf(g, page, line + 1).adjusted(-2, -2, 2, 2)).toAlignedRect();
    if (band.isEmpty()) return false;
    auto painted = [&](int l) {
        QImage img(band.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(-band.topLeft());
        page.paintLine(&p, slideshow::lineOrigin(g, page, l), l);
        p.end();
        return img;
    };
    const QImage upper = painted(line), lower = painted(line + 1);
    for (int y = 0; y < band.height(); ++y) {
        const QRgb* a = reinterpret_cast<const QRgb*>(upper.constScanLine(y));
        const QRgb* b = reinterpret_cast<const QRgb*>(lower.constScanLine(y));
        for (int x = 0; x < band.width(); ++x)
            if (qAlpha(a[x]) > 0 && qAlpha(b[x]) > 0) return true;
    }
    return false;
}
}  // namespace

class TestSlideshowCorpus : public QObject {
    Q_OBJECT
private slots:
    void everyVisibleDeckPaginatesAndFits() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        const auto pack = content::PackReader::openFile(QString::fromUtf8(MITHNAH_SLIDESHOW_PACK));
        QVERIFY2(pack.ok(), pack.ok() ? "" : pack.error().message.c_str());

        const QVector<Combo> combos = {
            {QSize(1920, 1080), 1.25, 1.0, true},   // the default wall
            {QSize(1920, 1080), 1.0, 1.0, true},    // the two other text sizes of the setting
            {QSize(1920, 1080), 1.5, 1.0, true},
            {QSize(1280, 720), 1.25, 1.0, false},
            {QSize(1280, 720), 1.5, 2.0, true},     // the extreme: smallest wall, largest text, largest scale
            {QSize(1280, 720), 1.0, 0.7, false},
            {QSize(1366, 768), 1.25, 1.15, false},
            {QSize(1920, 1080), 1.5, 2.0, false},
            {QSize(1280, 1024), 1.25, 1.6, true},   // where the lines stand closest
        };
        QElapsedTimer timer;
        timer.start();
        Totals all;
        for (const Combo& c : combos) {
            const ReadingGeometry g = slideshow::readingGeometry(c.window, c.textScale, c.fontScale);
            QVERIFY(slideshow::blockHeight(g, g.linesPerPage) <= g.stage.height() + 0.01);
            const text::TextStyle style = text::readingStyle(g.pixelSize);
            Totals t;
            int index = 0;
            for (const content::PackRecord& rec : pack.value().records()) {
                if (rec.hidden) continue;
                ++index;
                if (!c.fullCorpus && index % 13 != 0) continue;
                const auto deck = pack.value().loadDeck(rec.id);
                QVERIFY2(deck.ok(), qPrintable(rec.id));
                ++t.decks;
                const QVector<Page> pages = slideshow::TextPaginator::paginateWith(deck.value(), g);
                if (t.decks % 7 == 0 && slideshow::TextPaginator::paginateWith(deck.value(), g) != pages) {
                    ++t.unstable;
                    t.problem(QStringLiteral("unstable ") + rec.id);
                }
                t.pages += pages.size();
                t.maxPagesInDeck = qMax(t.maxPagesInDeck, static_cast<int>(pages.size()));
                if (pages.isEmpty()) {
                    ++t.emptyPages;
                    t.problem(QStringLiteral("no pages ") + rec.id);
                    continue;
                }
                QString joined, source;
                QString sourceText;
                QStringList lines;
                int last = -1;
                for (const content::Slide& s : deck.value().slides)
                    if (s.kind == QLatin1String("text") && !s.keepTogether) {
                        source += stripped(s.ar);
                        sourceText += s.ar + QLatin1Char('\n');
                    }
                for (const Page& p : pages) {
                    if (p.slideIndex < last) {
                        ++t.orderBroken;
                        t.problem(QStringLiteral("order ") + rec.id);
                    }
                    last = p.slideIndex;
                    if (!onThePhone(p)) {
                        ++t.notOnThePhone;
                        t.problem(QStringLiteral("not on the phone %1 slide %2").arg(rec.id).arg(p.slideIndex));
                    }
                    if (p.lines.isEmpty() && p.heading.isEmpty() && p.subtitle.isEmpty()) {
                        ++t.emptyPages;
                        t.problem(QStringLiteral("empty page ") + rec.id);
                    }
                    if (p.kind == QLatin1String("text")) {
                        ++t.textPages;
                        joined += stripped(p.lines.join(QString()));
                        lines += p.lines;
                        if (p.lines.size() > g.linesPerPage) {
                            ++t.tooManyLines;
                            t.problem(QStringLiteral("too many lines ") + rec.id);
                        }
                        const text::LaidText laid = text::layoutText(p.lines, style, g.stage.width());
                        if (laid.lineCount() != p.lines.size()) {
                            ++t.relayoutMismatch;
                            t.problem(QStringLiteral("relayout %1 lines != %2 in %3 slide %4").arg(laid.lineCount()).arg(p.lines.size()).arg(rec.id).arg(p.slideIndex));
                        }
                        if (laid.truncated()) ++t.truncated;
                        if (slideshow::blockHeight(g, laid.lineCount()) > g.stage.height() + 0.01) {
                            ++t.overHeight;
                            t.problem(QStringLiteral("height ") + rec.id);
                        }
                        const QRectF stage(0, g.stage.top() - 1, g.window.width(), g.stage.height() + 2);   // the sides have the margin, the title and the footer do not
                        for (int l = 0; l < laid.lineCount(); ++l) {
                            const QRectF ink = inkOf(g, laid, l);
                            if (!ink.isEmpty() && !stage.contains(ink)) {
                                ++t.outsideStage;
                                t.problem(QStringLiteral("outside the stage %1: %2").arg(rec.id, laid.lineText(l)));
                            }
                            if (l + 1 < laid.lineCount() && linesTouch(g, laid, l)) {
                                ++t.touching;
                                t.problem(QStringLiteral("lines touch %1: %2 / %3").arg(rec.id, laid.lineText(l), laid.lineText(l + 1)));
                            }
                        }
                        const text::GlyphStats gs = laid.stats();
                        t.missingGlyphs += gs.missing;
                        for (const QString& fam : gs.families)
                            if (fam != QLatin1String(theme::kReadingFamily)) ++t.foreignFamily;
                    } else {
                        // one page each; the overlay shrinks it to the stage: it must be able to, at a readable size
                        ++t.otherPages;
                        const QRectF box(0, 0, g.stage.width(), g.stage.height() * (p.kind == QLatin1String("title") ? 0.55 : 0.75));
                        const text::FitResult fr = text::fitToBox(p.lines.join(QLatin1Char('\n')), style, box.size(), 14, g.pixelSize, 0);
                        if (!fr.fits) {
                            ++t.unfitOther;
                            t.problem(QStringLiteral("does not fit ") + rec.id + QLatin1Char(' ') + p.kind);
                        }
                        t.minOtherPx = qMin(t.minOtherPx, fr.pixelSize);
                        const text::LaidText laid = text::layoutText(p.lines, text::readingStyle(fr.pixelSize), g.stage.width());
                        const text::GlyphStats gs = laid.stats();
                        t.missingGlyphs += gs.missing;
                    }
                }
                // at the largest scales a word wider than a line has to be broken; at the setting's sizes none is
                if (!readsInOrder(sourceText, lines, c.fontScale <= 1.0)) {
                    ++t.wordsLost;
                    t.problem(QStringLiteral("words changed ") + rec.id);
                }
                if (joined != source) {
                    ++t.textLost;
                    t.problem(QStringLiteral("text changed ") + rec.id);
                }
            }
            qInfo().noquote() << QStringLiteral("corpus %1x%2 text=%3 font=%4: px=%5 lines/page=%6 decks=%7 pages=%8 text_pages=%9 other_pages=%10 max_pages_in_deck=%11 min_other_px=%12")
                                     .arg(c.window.width()).arg(c.window.height()).arg(c.textScale).arg(c.fontScale).arg(g.pixelSize).arg(g.linesPerPage)
                                     .arg(t.decks).arg(t.pages).arg(t.textPages).arg(t.otherPages).arg(t.maxPagesInDeck).arg(t.minOtherPx);
            if (!t.firstProblem.isEmpty()) qWarning().noquote() << "first problem:" << t.firstProblem;
            QCOMPARE(t.relayoutMismatch, 0);
            QCOMPARE(t.truncated, 0);
            QCOMPARE(t.overHeight, 0);
            QCOMPARE(t.outsideStage, 0);
            QCOMPARE(t.touching, 0);
            QCOMPARE(t.wordsLost, 0);
            QCOMPARE(t.tooManyLines, 0);
            QCOMPARE(t.missingGlyphs, 0);
            QCOMPARE(t.foreignFamily, 0);
            QCOMPARE(t.unfitOther, 0);
            if (c.window == QSize(1920, 1080) && c.fontScale <= 1.0) QVERIFY2(t.minOtherPx >= 28, "a title/note/step page shrank below 28 px on the default wall");
            QCOMPARE(t.textLost, 0);
            QCOMPARE(t.unstable, 0);
            QCOMPARE(t.emptyPages, 0);
            QCOMPARE(t.orderBroken, 0);
            QCOMPARE(t.notOnThePhone, 0);
            all.pages += t.pages;
            all.decks += t.decks;
        }
        qInfo().noquote() << QStringLiteral("corpus total: combos=%1 deck_runs=%2 pages=%3 runtime_ms=%4").arg(combos.size()).arg(all.decks).arg(all.pages).arg(timer.elapsed());
    }
};

QTEST_MAIN(TestSlideshowCorpus)
#include "test_slideshow_corpus.moc"
