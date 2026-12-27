// The slideshow state machine over a fake paginator: every command and edge of spec-content-slideshow-remote.md (OPEN, CLOSE, NEXT,
// PREV, FIRST, LAST, GOTO clamped, BLANK toggle and explicit, blank reset on navigation, custom deck limits, tasbih layout), the
// "changed" result that decides whether anything is broadcast, repagination and the fake's own contract.
#include <QtTest>

#include <QFile>

#include <functional>
#include <limits>
#include <vector>

#include "content/deck_builder.h"
#include "slideshow/slideshow.h"
#include "fake_paginator.h"

using namespace mithnah;
using namespace mithnah::slideshow;
using content::Deck;
using content::DeckKind;
using slideshowtest::LinePaginator;
using slideshowtest::makeDeck;

namespace {
QString code(const common::Error& e) { return QString::fromStdString(e.code); }
}  // namespace

class TestSlideshow : public QObject {
    Q_OBJECT
private slots:
    // --- the fake keeps the paginator contract ----------------------------------------------------------------------------------------
    void fakePaginatorContract() {
        LinePaginator p(2);
        Deck d = makeDeck(QStringLiteral("x"), 5);
        content::Slide section;
        section.kind = QStringLiteral("section");
        section.ar = QStringLiteral("قسم");
        d.slides.insert(4, section);
        content::Slide keep;
        keep.kind = QStringLiteral("text");
        keep.ar = QStringLiteral("أ\nب\nج");
        keep.keepTogether = true;
        d.slides.append(keep);
        content::Slide empty;
        empty.kind = QStringLiteral("text");
        empty.ar = QStringLiteral("  \n ");
        d.slides.append(empty);
        const QVector<Page> pages = p.paginate(d);
        // title | text 1,2 | text 3 (cut by the section) | section | text 4,5 | keepTogether (3 lines, one page); the empty slide: none
        QCOMPARE(pages.size(), 6);
        QCOMPARE(pages.at(0).kind, QStringLiteral("title"));
        QCOMPARE(pages.at(1).lines.size(), 2);
        QCOMPARE(pages.at(2).lines.size(), 1);
        QCOMPARE(pages.at(3).kind, QStringLiteral("section"));
        QCOMPARE(pages.at(4).lines.size(), 2);
        QCOMPARE(pages.at(5).lines.size(), 3);
        int last = -1;
        for (const Page& pg : pages) {
            QVERIFY(!pg.lines.isEmpty());
            QVERIFY(pg.slideIndex >= last);
            last = pg.slideIndex;
        }
        QCOMPARE(p.paginate(d), pages);  // deterministic
    }

    // --- open / close -----------------------------------------------------------------------------------------------------------------
    void openAndSnapshot() {
        LinePaginator p(2);
        Slideshow s(p);
        QVERIFY(!s.active());
        QCOMPARE(s.snapshot(), SlideshowSnapshot());
        QVERIFY(!s.currentPage());
        QVERIFY(!s.deck());
        auto r = s.open(makeDeck(QStringLiteral("kumayl"), 5, DeckKind::Dua));
        QVERIFY(r.ok());
        QVERIFY(r.value());
        QVERIFY(s.active());
        QCOMPARE(s.pageCount(), 4);  // title + ceil(5/2) = 3
        QCOMPARE(s.page(), 0);
        QVERIFY(!s.blanked());
        QCOMPARE(s.snapshot().deck.id, QStringLiteral("kumayl"));
        QCOMPARE(s.snapshot().deck.kind, DeckKind::Dua);
        QCOMPARE(s.snapshot().deck.title, QStringLiteral("عنوان kumayl"));
        QCOMPARE(s.snapshot().deck.subtitle, QStringLiteral("فرعي"));
        QCOMPARE(s.snapshot().deck.source, QStringLiteral("مصدر"));
        QCOMPARE(s.currentPage()->kind, QStringLiteral("title"));
        QCOMPARE(s.pageAt(1)->lines, (QStringList{QStringLiteral("سطر 1"), QStringLiteral("سطر 2")}));
        QVERIFY(!s.pageAt(-1));
        QVERIFY(!s.pageAt(4));
        QVERIFY(s.deck());
    }

    void openKeepsTheRealKind() {
        // old defect 23: the IPC layer overwrote the kind; here every kind survives as given
        for (DeckKind k : {DeckKind::Dua, DeckKind::Ziyarah, DeckKind::Taqib, DeckKind::Tasbih, DeckKind::Custom}) {
            LinePaginator p;
            Slideshow s(p);
            QVERIFY(s.open(makeDeck(QStringLiteral("d"), 2, k)).ok());
            QCOMPARE(s.snapshot().deck.kind, k);
        }
    }

    void openRefusals() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 3)).ok());
        s.next();
        const SlideshowSnapshot before = s.snapshot();

        Deck noId = makeDeck(QString(), 3);
        auto r1 = s.open(noId);
        QVERIFY(!r1.ok());
        QCOMPARE(code(r1.error()), QString(errors::kBadDeck));

        Deck noSlides = makeDeck(QStringLiteral("b"), 0);
        noSlides.slides.clear();
        auto r2 = s.open(noSlides);
        QVERIFY(!r2.ok());
        QCOMPARE(code(r2.error()), QString(errors::kEmptyDeck));

        p.forceEmpty = true;
        auto r3 = s.open(makeDeck(QStringLiteral("c"), 3));
        QVERIFY(!r3.ok());
        QCOMPARE(code(r3.error()), QString(errors::kEmptyDeck));
        p.forceEmpty = false;

        p.extraPages = kMaxPages;  // more than the protocol allows
        auto r4 = s.open(makeDeck(QStringLiteral("d"), 3));
        QVERIFY(!r4.ok());
        QCOMPARE(code(r4.error()), QString(errors::kTooManyPages));
        p.extraPages = 0;

        QCOMPARE(s.snapshot(), before);  // a refused open leaves the open deck alone
    }

    void openStartPageIsClamped() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6), 2).ok());
        QCOMPARE(s.page(), 2);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6), 99).ok());
        QCOMPARE(s.page(), s.pageCount() - 1);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6), -5).ok());
        QCOMPARE(s.page(), 0);
    }

    void openReplacesAndResets() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 8)).value());
        s.goTo(3);
        s.blank(true);
        auto r = s.open(makeDeck(QStringLiteral("b"), 2));
        QVERIFY(r.ok() && r.value());
        QCOMPARE(s.snapshot().deck.id, QStringLiteral("b"));
        QCOMPARE(s.page(), 0);
        QVERIFY(!s.blanked());
        QCOMPARE(s.pageCount(), 2);
    }

    void reopeningTheSameDeckIsNoChange() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 4)).value());
        auto again = s.open(makeDeck(QStringLiteral("a"), 4));
        QVERIFY(again.ok());
        QVERIFY(!again.value());
        // an edited custom deck with the same id and the same page count is not "the same"
        Deck edited = makeDeck(QStringLiteral("a"), 4);
        edited.slides[1].ar = QStringLiteral("نص معدل");
        QVERIFY(s.open(edited).value());
        // same deck but the reader was further on: opening resets the page, which is a change
        s.next();
        QVERIFY(s.open(edited).value());
        QCOMPARE(s.page(), 0);
        // blanked: reopening unblanks, a change
        s.blank(true);
        QVERIFY(s.open(edited).value());
        QVERIFY(!s.blanked());
    }

    void closeAndClosedCommands() {
        LinePaginator p;
        Slideshow s(p);
        // everything is a no-op while closed
        QVERIFY(!s.close());
        QVERIFY(!s.next());
        QVERIFY(!s.prev());
        QVERIFY(!s.first());
        QVERIFY(!s.last());
        QVERIFY(!s.goTo(3));
        QVERIFY(!s.blank());
        QVERIFY(!s.blank(true));
        QVERIFY(!s.repaginate());
        QCOMPARE(s.snapshot(), SlideshowSnapshot());

        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 4)).value());
        s.next();
        s.blank(true);
        QVERIFY(s.close());
        QCOMPARE(s.snapshot(), SlideshowSnapshot());  // blank, page and deck are all gone
        QVERIFY(!s.currentPage());
        QVERIFY(!s.close());
        QVERIFY(!s.blank(false));
        // the next open does not inherit anything
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 4)).value());
        QCOMPARE(s.page(), 0);
        QVERIFY(!s.blanked());
    }

    // --- navigation ------------------------------------------------------------------------------------------------------------------
    void nextPrevFirstLast() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6)).value());  // title + 3 = 4 pages
        QCOMPARE(s.pageCount(), 4);
        QVERIFY(!s.prev());  // at the first page: nothing
        QVERIFY(!s.first());
        QCOMPARE(s.page(), 0);
        QVERIFY(s.next());
        QCOMPARE(s.page(), 1);
        QVERIFY(s.next());
        QVERIFY(s.next());
        QCOMPARE(s.page(), 3);
        QVERIFY(!s.next());  // at the last page: nothing
        QVERIFY(!s.last());
        QCOMPARE(s.page(), 3);
        QVERIFY(s.prev());
        QCOMPARE(s.page(), 2);
        QVERIFY(s.first());
        QCOMPARE(s.page(), 0);
        QVERIFY(s.last());
        QCOMPARE(s.page(), 3);
    }

    void gotoIsClamped() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6)).value());
        QVERIFY(s.goTo(2));
        QCOMPARE(s.page(), 2);
        QVERIFY(!s.goTo(2));  // the page it is on
        QVERIFY(s.goTo(100));
        QCOMPARE(s.page(), 3);
        QVERIFY(!s.goTo(std::numeric_limits<int>::max()));
        QCOMPARE(s.page(), 3);
        QVERIFY(s.goTo(-1));
        QCOMPARE(s.page(), 0);
        QVERIFY(!s.goTo(std::numeric_limits<int>::min()));
        QCOMPARE(s.page(), 0);
        QVERIFY(s.goTo(1));
        QCOMPARE(s.page(), 1);
    }

    void singlePageDeck() {
        LinePaginator p;
        Slideshow s(p);
        Deck d = makeDeck(QStringLiteral("one"), 0);  // just the title slide
        QVERIFY(s.open(d).ok());
        QCOMPARE(s.pageCount(), 1);
        QVERIFY(!s.next());
        QVERIFY(!s.prev());
        QVERIFY(!s.first());
        QVERIFY(!s.last());
        QVERIFY(!s.goTo(7));
    }

    // --- blank ------------------------------------------------------------------------------------------------------------------------
    void blankToggleAndExplicit() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6)).value());
        QVERIFY(s.blank());          // toggle on
        QVERIFY(s.blanked());
        QVERIFY(s.blank());          // toggle off
        QVERIFY(!s.blanked());
        QVERIFY(s.blank(true));      // explicit on
        QVERIFY(!s.blank(true));     // already on: no change
        QVERIFY(s.blanked());
        QVERIFY(s.blank(false));
        QVERIFY(!s.blank(false));    // already off: no change
        QVERIFY(!s.blanked());
        QCOMPARE(s.page(), 0);       // blank never moves the page
    }

    void everyNavigationClearsBlank() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6)).value());
        struct Case { const char* name; std::function<bool()> go; };
        const std::vector<Case> cases = {
            {"next", [&] { return s.next(); }},
            {"prev", [&] { return s.prev(); }},
            {"first", [&] { return s.first(); }},
            {"last", [&] { return s.last(); }},
            {"goto", [&] { return s.goTo(1); }},
        };
        for (const Case& c : cases) {
            s.goTo(1);
            s.blank(true);
            QVERIFY2(s.blanked(), c.name);
            QVERIFY2(c.go(), c.name);  // a change at least because blank was cleared
            QVERIFY2(!s.blanked(), c.name);
        }
    }

    void navigationThatCannotMoveStillClearsBlank() {
        LinePaginator p;
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6)).value());
        s.last();
        s.blank(true);
        QVERIFY(s.next());  // page does not move, blank clears: that IS a change, and a broadcast
        QVERIFY(!s.blanked());
        QCOMPARE(s.page(), 3);
        QVERIFY(!s.next());  // now it is a real no-op
        s.first();
        s.blank(true);
        QVERIFY(s.prev());
        QVERIFY(!s.blanked());
        QVERIFY(!s.prev());
        s.blank(true);
        QVERIFY(s.goTo(0));
        QVERIFY(!s.blanked());
    }

    // --- custom decks and tasbih ------------------------------------------------------------------------------------------------------
    void customDeckPages() {
        LinePaginator p(2);
        Slideshow s(p);
        auto deck = content::buildCustomDeck(content::CustomItem{QStringLiteral("custom:1"), QStringLiteral("دعاء"), QString(),
                                                                 QStringLiteral("أ\nب\nج\nد\nهـ")});
        QVERIFY(deck.ok());
        QVERIFY(s.open(deck.value()).value());
        QCOMPARE(s.pageCount(), 1 + 3);  // title + 5 lines at 2 per page
        QCOMPARE(s.snapshot().deck.kind, DeckKind::Custom);
        QCOMPARE(s.snapshot().deck.id, QStringLiteral("custom-1"));
        QCOMPARE(s.currentPage()->kind, QStringLiteral("title"));
        QCOMPARE(s.currentPage()->subtitle, QStringLiteral("دعاء مضاف من المسجد"));
    }

    void tasbihIsOnePageWhateverThePageSize() {
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/data/tasbih.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        auto t = content::parseTasbihJson(f.readAll());
        QVERIFY(t.ok());
        const Deck deck = content::buildTasbihDeck(t.value());
        for (int maxLines : {1, 2, 3, 10}) {
            LinePaginator p(maxLines);
            Slideshow s(p);
            QVERIFY(s.open(deck).ok());
            QCOMPARE(s.pageCount(), 2);  // title page + ONE page with all three phrases
            QCOMPARE(s.snapshot().deck.kind, DeckKind::Tasbih);
            QCOMPARE(s.pageAt(1)->lines.size(), 3);
            QCOMPARE(s.pageAt(1)->lines.at(0), QStringLiteral("٣٤ × اللهُ أَكْبَرُ"));
        }
    }

    // --- a real deck: the badge equals the pages shown ----------------------------------------------------------------------------------
    void realDeckWalk() {
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/decks/kumayl.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        auto deck = content::parseDeckJson(f.readAll());
        QVERIFY(deck.ok());
        LinePaginator p(2);
        Slideshow s(p);
        QVERIFY(s.open(deck.value()).ok());
        const int total = s.pageCount();
        QVERIFY(total > 20);
        int shown = 1;
        while (s.next()) ++shown;
        QCOMPARE(shown, total);  // the badge "X of Y" ends at Y after exactly Y-1 NEXTs
        QCOMPARE(s.page(), total - 1);
        int back = 1;
        while (s.prev()) ++back;
        QCOMPARE(back, total);
        QCOMPARE(s.page(), 0);
        // PREV lands on the previous page and NEXT on the following one (the paginator is stable between calls)
        s.goTo(7);
        const Page at7 = *s.currentPage();
        s.next();
        s.prev();
        QCOMPARE(*s.currentPage(), at7);
    }

    // --- repagination -----------------------------------------------------------------------------------------------------------------
    void repaginateKeepsThePlace() {
        LinePaginator p(2);
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 12)).value());  // title + 6 pages of text
        QCOMPARE(s.pageCount(), 7);
        s.goTo(4);  // lines 7-8
        QCOMPARE(s.currentPage()->lines.first(), QStringLiteral("سطر 7"));
        QVERIFY(!s.repaginate());  // same settings: nothing changed
        p.maxLines = 3;
        QVERIFY(s.repaginate());
        QCOMPARE(s.pageCount(), 5);  // title + 4
        // the page that starts at or before the reader's slide (they were reading slide 7: pages of 3 start at 7)
        QCOMPARE(s.currentPage()->lines.first(), QStringLiteral("سطر 7"));
        QCOMPARE(s.page(), 3);
        QVERIFY(!s.blanked());
        p.maxLines = 1;
        QVERIFY(s.repaginate());
        QCOMPARE(s.pageCount(), 13);
        QCOMPARE(s.currentPage()->lines.first(), QStringLiteral("سطر 7"));
    }

    /// Ruling 901: the phone shows the page's text, so other lines on a page of the same number are a change to tell.
    void repaginateTellsOfOtherLinesUnderTheSameNumbers() {
        LinePaginator p(3);
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 5)).value());  // title, lines 1-3, lines 4-5
        s.goTo(1);
        const SlideshowSnapshot before = s.snapshot();
        p.maxLines = 4;  // title, lines 1-4, line 5
        QVERIFY(s.repaginate());
        QCOMPARE(s.snapshot(), before);
        QCOMPARE(s.currentPage()->lines.size(), 4);
        QVERIFY(!s.repaginate());
    }

    void repaginateKeepsBlankAndClampsWhenFewer() {
        LinePaginator p(1);
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 10)).value());
        s.last();
        s.blank(true);
        p.maxLines = 5;
        QVERIFY(s.repaginate());
        QVERIFY(s.blanked());
        QCOMPARE(s.page(), s.pageCount() - 1);
        QCOMPARE(s.pageCount(), 3);
    }

    void repaginateRefusesAnEmptyResult() {
        LinePaginator p(2);
        Slideshow s(p);
        QVERIFY(s.open(makeDeck(QStringLiteral("a"), 6)).value());
        s.next();
        p.forceEmpty = true;
        QVERIFY(!s.repaginate());
        QCOMPARE(s.page(), 1);
        QCOMPARE(s.pageCount(), 4);
        QVERIFY(s.currentPage());
    }
};

QTEST_APPLESS_MAIN(TestSlideshow)
#include "test_slideshow.moc"
