// The slideshow screen over a real AppRuntime on the offscreen platform (work order 4-3). Keys go through the window (the real router),
// never into the overlay directly.
#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTest>

#include <functional>
#include <limits>

#include "fonts/font_set.h"
#include "shell_fixture.h"
#include "slideshow/reading_layout.h"
#include "slideshow/slideshow_overlay.h"
#include "slideshow/slideshow_wiring.h"
#include "slideshow/strings_ar.h"
#include "slideshow/text_paginator.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"

using namespace mithnah;
using testutil::ShellFixture;
using slideshow::Page;

namespace {

slideshow::SlideshowWiring g_wiring;
void wire(shell::FeatureHost& host) { g_wiring = slideshow::wireSlideshow(host); }

QString verse(int n) {
    // long enough to wrap to several lines at 1280x720 / 80 px; distinct per n so a page is recognisable
    QString s;
    for (int i = 0; i < 9; ++i) s += QStringLiteral("اللّٰهُمَّ صَلِّ عَلَىٰ مُحَمَّدٍ وَآلِ مُحَمَّدٍ ") + text::arabicIndicNumber(n) + QLatin1Char(' ');
    return s.trimmed();
}

content::Deck makeDeck(const QString& id, int verses, bool withSection = true) {
    content::Deck d;
    d.kind = content::DeckKind::Dua;
    d.id = id;
    d.title = QStringLiteral("دعاء الاختبار");
    d.subtitle = QStringLiteral("فرعي");
    d.source = QStringLiteral("مفاتيح الجنان");
    content::Slide t;
    t.kind = QStringLiteral("title");
    t.ar = d.title;
    t.subtitle = d.subtitle;
    d.slides.append(t);
    for (int i = 1; i <= verses; ++i) {
        content::Slide s;
        s.kind = QStringLiteral("text");
        s.ar = verse(i);
        d.slides.append(s);
        if (withSection && i == verses / 2) {
            content::Slide sec;
            sec.kind = QStringLiteral("section");
            sec.ar = QStringLiteral("قسم");
            d.slides.append(sec);
        }
    }
    return d;
}

}  // namespace

class TestSlideshowUi : public QObject {
    Q_OBJECT
    ShellFixture f;

    void startWall() {
        f.start({{"slideshow", &wire}});
        if (QTest::currentTestFailed()) return;
    }
    appstate::AppState& st() { return f.rt->state(); }
    slideshow::SlideshowOverlay* ov() { return qobject_cast<slideshow::SlideshowOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kSlideshow))); }
    int page() { return st().slideshow().page(); }
    QStringList shown() { return st().slideshow().currentPage() ? st().slideshow().currentPage()->lines : QStringList(); }
    /// A click where no button ever stands: it shows the buttons, or starts their six seconds again.
    void reveal() { QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, QPoint(200, 200)); }

private slots:
    void init() {
        f.rt.reset();
        f.screens.clear();
    }

    // --- geometry -------------------------------------------------------------------------------------------------------------------
    void geometryIsAPureFunctionAndFitsTheStage() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(800, 600), QSize(10, 10)}) {
            for (double ts : {1.0, 1.25, 1.5}) {
                for (double fs : {0.7, 1.0, 1.15, 2.0}) {
                    const auto a = slideshow::readingGeometry(sz, ts, fs);
                    const auto b = slideshow::readingGeometry(sz, ts, fs);
                    QVERIFY(a == b);
                    QVERIFY2(slideshow::blockHeight(a, a.linesPerPage) <= a.stage.height() + 0.01, qPrintable(QStringLiteral("%1x%2 ts=%3 fs=%4").arg(sz.width()).arg(sz.height()).arg(ts).arg(fs)));
                    QVERIFY(a.linesPerPage >= 1 && a.linesPerPage <= slideshow::kMaxLinesPerPage);
                    QVERIFY(a.linesPerPage == 1 || a.pitch >= 2.15 * a.pixelSize);
                    QVERIFY(a.pixelSize >= 12);
                }
            }
        }
        // three, three and two lines a page at the three text sizes of the setting, on every common wall; the letters keep their sizes
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1600, 900), QSize(1920, 1080), QSize(2560, 1440), QSize(3840, 2160)}) {
            QCOMPARE(slideshow::readingGeometry(sz, 1.0, 1.0).linesPerPage, 3);
            QCOMPARE(slideshow::readingGeometry(sz, 1.25, 1.0).linesPerPage, 3);
            QCOMPARE(slideshow::readingGeometry(sz, 1.5, 1.0).linesPerPage, 2);
        }
        QCOMPARE(slideshow::readingGeometry(QSize(1920, 1080), 1.0, 1.0).pixelSize, 96);
        QCOMPARE(slideshow::readingGeometry(QSize(1920, 1080), 1.25, 1.0).pixelSize, 116);   // a little under 120, for three lines whose marks never meet
        QCOMPARE(slideshow::readingGeometry(QSize(1920, 1080), 1.5, 1.0).pixelSize, 144);
        // the largest scale on a small wall is capped, not overflowing
        const auto big = slideshow::readingGeometry(QSize(1280, 720), 1.5, 2.0);
        QVERIFY(big.linesPerPage >= 1);
        QVERIFY(slideshow::blockHeight(big, 1) <= big.stage.height());
        QVERIFY(slideshow::readingGeometry(QSize(1920, 1080), 1.25, 2.0).pixelSize > slideshow::readingGeometry(QSize(1920, 1080), 1.25, 1.0).pixelSize);
    }

    void theSlideshowClosesAfterThreeHoursWithoutInputAndNotBefore() {   // ruling 146
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 5)).applied());
        QVERIFY(ov());
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        f.key(Qt::Key_Left);   // input at 0
        now = 2 * 60 * 60 * 1000 + 59 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY(ov());
        now = 3 * 60 * 60 * 1000 + 1000;
        f.ov().idleCheck();
        QVERIFY(!ov());
        QVERIFY(!st().slideshow().active());   // back on the wall, the state agrees
    }

    void fontScaleClampsAndStepsLikeTheOldRange() {
        using namespace slideshow;
        QCOMPARE(clampFontScale(0.1), 0.7);
        QCOMPARE(clampFontScale(9), 2.0);
        QCOMPARE(clampFontScale(std::numeric_limits<double>::quiet_NaN()), 1.0);
        QCOMPARE(steppedFontScale(1.0, +1), 1.15);
        QCOMPARE(steppedFontScale(1.0, -1), 0.85);
        QCOMPARE(steppedFontScale(2.0, +1), 2.0);
        QCOMPARE(steppedFontScale(0.7, -1), 0.7);
        double s = 1.0;
        for (int i = 0; i < 20; ++i) s = steppedFontScale(s, +1);
        QCOMPARE(s, 2.0);
    }

    // --- paginator -------------------------------------------------------------------------------------------------------------------
    void paginatorIsStableAndKeepsTheTextExactly() {
        QVERIFY(fonts::loadReadingFont().ok());
        const content::Deck d = makeDeck(QStringLiteral("t"), 6);
        const auto g = slideshow::readingGeometry(QSize(1280, 720), 1.25, 1.0);
        const QVector<Page> a = slideshow::TextPaginator::paginateWith(d, g);
        const QVector<Page> b = slideshow::TextPaginator::paginateWith(d, g);
        QCOMPARE(a, b);
        QVERIFY(a.size() > d.slides.size());  // verses really wrap into several pages
        int last = -1;
        QString joined;
        for (const Page& p : a) {
            QVERIFY(!p.lines.isEmpty());
            QVERIFY(p.slideIndex >= last);
            last = p.slideIndex;
            if (p.kind == QLatin1String("text")) {
                QVERIFY(p.lines.size() <= g.linesPerPage);
                joined += p.lines.join(QString());
            }
        }
        QString source;
        for (const auto& s : d.slides)
            if (s.kind == QLatin1String("text")) source += s.ar;
        // whitespace at the wrap points is the only difference allowed
        auto strip = [](QString s) { return s.remove(QLatin1Char(' ')); };
        QCOMPARE(strip(joined), strip(source));
        // every text page really is laid out in as many lines as it holds (the overlay draws exactly Page::lines)
        const text::TextStyle style = text::readingStyle(g.pixelSize);
        for (const Page& p : a) {
            if (p.kind != QLatin1String("text")) continue;
            const text::LaidText t = text::layoutText(p.lines, style, g.stage.width());
            QCOMPARE(t.lineCount(), p.lines.size());
            QVERIFY(!t.truncated());
        }
        // another size gives other pages (the badge follows the screen, not the other way round)
        const auto g2 = slideshow::readingGeometry(QSize(1280, 720), 1.25, 2.0);
        QVERIFY(slideshow::TextPaginator::paginateWith(d, g2) != a);
    }

    /// Finding 2: a phrase that fits a page is never parted by a page turn; a longer one fills its pages.
    void aPhraseThatFitsAPageStartsANewPageRatherThanBreak() {
        QVERIFY(fonts::loadReadingFont().ok());
        const auto g = slideshow::readingGeometry(QSize(1920, 1080), 1.25, 1.0);
        QCOMPARE(g.linesPerPage, 3);
        auto phrase = [&](int lines) {
            QString s = QStringLiteral("اللّٰهُمَّ");
            while (text::layoutText(s, text::readingStyle(g.pixelSize), g.stage.width()).lineCount() < lines) s += QStringLiteral(" صَلِّ");
            return s;
        };
        content::Deck d = makeDeck(QStringLiteral("p"), 0, false);
        for (int lines : {1, 2, 2, 2, 1, 5, 2}) {
            content::Slide s;
            s.kind = QStringLiteral("text");
            s.ar = phrase(lines);
            d.slides.append(s);
        }
        QVector<int> sizes, slides;
        for (const Page& p : slideshow::TextPaginator::paginateWith(d, g)) {
            if (p.kind != QLatin1String("text")) continue;
            sizes << p.lines.size();
            slides << p.slideIndex;
        }
        QCOMPARE(sizes, (QVector<int>{3, 2, 3, 3, 2, 2}));   // 1+2 | 2 | 2+1 | 5 = 3+2 | 2
        QCOMPARE(slides, (QVector<int>{1, 3, 4, 6, 6, 7}));
    }

    /// Finding 2: «كُلَّ شَيْءٍ» stood alone on the second line. A phrase keeps its number of lines, and they are of about the same length.
    void theLastWordsOfAPhraseDoNotStandAlone() {
        QVERIFY(fonts::loadReadingFont().ok());
        const auto g = slideshow::readingGeometry(QSize(1920, 1080), 1.25, 1.0);
        content::Deck d = makeDeck(QStringLiteral("b"), 0, false);
        content::Slide s;
        s.kind = QStringLiteral("text");
        s.ar = QStringLiteral("اَللّٰهُمَّ اِنِّي اَسْاَلُكَ بِرَحْمَتِكَ الَّتِي وَسِعَتْ كُلَّ شَيْءٍ");
        d.slides.append(s);
        const text::TextStyle style = text::readingStyle(g.pixelSize);
        QCOMPARE(text::layoutText(s.ar, style, g.stage.width()).lineCount(), 2);
        const QVector<Page> pages = slideshow::TextPaginator::paginateWith(d, g);
        QCOMPARE(pages.size(), 2);
        QCOMPARE(pages.at(1).lines.size(), 2);
        QCOMPARE(pages.at(1).lines.join(QString()), s.ar);
        const text::LaidText t = text::layoutText(pages.at(1).lines, style, g.stage.width());
        QVERIFY2(t.lineWidth(1) > 0.6 * t.lineWidth(0) && t.lineWidth(0) > 0.6 * t.lineWidth(1), qPrintable(pages.at(1).lines.join(QStringLiteral(" / "))));
    }

    void aTasbihStyleSlideIsOnePageWhateverTheSize() {
        content::Deck d = makeDeck(QStringLiteral("k"), 0, false);
        content::Slide keep;
        keep.kind = QStringLiteral("text");
        keep.ar = QStringLiteral("٣٤ × اللهُ أَكْبَرُ\n٣٣ × الْحَمْدُ لِلّٰهِ\n٣٣ × سُبْحانَ اللهِ");
        keep.keepTogether = true;
        d.slides.append(keep);
        const QVector<Page> pages = slideshow::TextPaginator::paginateWith(d, slideshow::readingGeometry(QSize(1280, 720), 1.5, 2.0));
        QCOMPARE(pages.size(), 2);
        QCOMPARE(pages.at(1).lines.size(), 3);
    }

    // --- overlay: keys (RTL) ---------------------------------------------------------------------------------------------------------
    void leftIsNextRightIsPrevious() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 5)).applied());
        QVERIFY(ov());
        QCOMPARE(page(), 0);
        f.key(Qt::Key_Left);
        QCOMPARE(page(), 1);
        f.key(Qt::Key_Left);
        QCOMPARE(page(), 2);
        f.key(Qt::Key_Right);
        QCOMPARE(page(), 1);
        f.key(Qt::Key_PageDown);
        QCOMPARE(page(), 2);
        f.key(Qt::Key_PageUp);
        QCOMPARE(page(), 1);
        f.key(Qt::Key_Space);
        QCOMPARE(page(), 2);
        f.key(Qt::Key_End);
        QCOMPARE(page(), st().slideshow().pageCount() - 1);
        f.key(Qt::Key_Left);  // already last: nothing moves and nothing is broadcast
        QCOMPARE(page(), st().slideshow().pageCount() - 1);
        f.key(Qt::Key_Home);
        QCOMPARE(page(), 0);
        f.key(Qt::Key_Right);  // already first
        QCOMPARE(page(), 0);
    }

    void blankKeysToggleAndNavigationClearsBlank() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        f.key(Qt::Key_B);
        QVERIFY(st().slideshow().blanked());
        f.key(Qt::Key_B);
        QVERIFY(!st().slideshow().blanked());
        f.key(Qt::Key_Period);
        QVERIFY(st().slideshow().blanked());
        f.key(Qt::Key_Left);
        QVERIFY(!st().slideshow().blanked());
    }

    void escClosesTheDeckAndTheOverlayOnlyOnce() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
        f.key(Qt::Key_Escape);
        QVERIFY(!st().slideshow().active());
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
        QCOMPARE(f.ov().count(), 0);
    }

    void aDeckOpenedByThePhoneShowsAndClosesTheOverlay() {
        startWall();
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
        st().openDeck(makeDeck(QStringLiteral("phone"), 3));
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
        st().slideshowClose();  // the phone's close
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
    }

    void typingInAFieldOnTopNeverReachesTheSlideshow() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 4)).applied());
        struct SearchPanel : shell::Overlay {
            QLineEdit* edit;
            explicit SearchPanel(QWidget* p) : shell::Overlay(QString::fromLatin1(shell::ids::kLibrary), shell::level::kLibrary, p), edit(new QLineEdit(this)) {}
        };
        f.ov().registerFactory(QString::fromLatin1(shell::ids::kLibrary), [](QWidget* p) -> shell::Overlay* { return new SearchPanel(p); });
        auto* panel = static_cast<SearchPanel*>(f.ov().open(QString::fromLatin1(shell::ids::kLibrary)));
        QVERIFY(panel);
        panel->edit->setFocus();
        QCOMPARE(QApplication::focusWidget(), panel->edit);
        const auto before = st().slideshow().snapshot();
        const qint64 rev = st().rev();
        f.key(Qt::Key_B);
        f.key(Qt::Key_Period);
        f.key(Qt::Key_Space);
        f.key(Qt::Key_Left);  // moves the cursor in the field, not the page
        QCOMPARE(st().slideshow().snapshot(), before);
        QCOMPARE(st().rev(), rev);
        QCOMPARE(panel->edit->text().size(), 3);  // b . and space were typed
        // Esc closes the panel only; the deck stays open
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kLibrary)));
        QVERIFY(st().slideshow().active());
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
    }

    // --- the two guarantees of the work order -----------------------------------------------------------------------------------------
    void backLandsOnThePreviousPageNotTheFirstSubPageOfThePreviousSlide() {
        startWall();
        const content::Deck d = makeDeck(QStringLiteral("a"), 6);
        QVERIFY(st().openDeck(d).applied());
        const QVector<Page> pages = slideshow::TextPaginator::paginateWith(d, ov()->geometry());
        // find the section page and the first page after it
        int section = -1;
        for (int i = 0; i < pages.size(); ++i)
            if (pages.at(i).kind == QLatin1String("section")) section = i;
        QVERIFY(section > 2);
        // the section follows a multi-page run of text: its last sub-page is what Right must show
        QVERIFY(pages.at(section - 1).slideIndex != pages.at(section - 2).slideIndex || pages.at(section - 1).kind == pages.at(section - 2).kind);
        f.key(Qt::Key_End);
        st().slideshowGoto(section + 1);
        QCOMPARE(page(), section + 1);
        f.key(Qt::Key_Right);
        QCOMPARE(page(), section);
        f.key(Qt::Key_Right);  // across the boundary: N-1 is the LAST page of the earlier slide, not its first
        QCOMPARE(page(), section - 1);
        QCOMPARE(shown(), pages.at(section - 1).lines);
        QVERIFY(section - 1 > 1);  // the earlier run has several pages, and we did not jump to its first
        f.key(Qt::Key_Left);
        QCOMPARE(page(), section);
    }

    void theBadgeEqualsThePagesShownAndEveryPageShowsOnce() {
        startWall();
        const content::Deck d = makeDeck(QStringLiteral("a"), 5);
        QVERIFY(st().openDeck(d).applied());
        const QVector<Page> pages = slideshow::TextPaginator::paginateWith(d, ov()->geometry());
        const int count = st().slideshow().pageCount();
        QCOMPARE(count, pages.size());
        QVERIFY(count > 5);
        QSet<int> seen;
        for (int i = 0; i < count; ++i) {
            QCOMPARE(page(), i);
            QCOMPARE(ov()->badgeText(), slideshow::strings::pageBadge(i, count));
            QVERIFY(ov()->badgeText().contains(text::arabicIndicNumber(i + 1)));
            QCOMPARE(shown(), pages.at(i).lines);
            QCOMPARE(st().snapshot().slideshow.pageCount, count);  // what the phone is told
            seen.insert(i);
            f.key(Qt::Key_Left);
        }
        QCOMPARE(seen.size(), count);
        QCOMPARE(page(), count - 1);
    }

    // --- chrome ----------------------------------------------------------------------------------------------------------------------
    void movingTheMouseShowsNothing() {   // ruling 901
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        auto* o = ov();
        QVERIFY(!o->chromeVisible());
        QVERIFY(o->closeButtonRect().isNull());
        QTest::mouseMove(o, QPoint(200, 200));
        QTest::mouseMove(o, QPoint(210, 210));
        QMouseEvent move(QEvent::MouseMove, QPointF(300, 300), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(o, &move);
        QVERIFY(!o->chromeVisible());
        QVERIFY(o->closeButtonRect().isNull() && o->smallerButtonRect().isNull() && o->largerButtonRect().isNull());
        QVERIFY(o->prevButtonRect().isNull() && o->nextButtonRect().isNull());
    }

    void theKeyboardDrivesTheDeckWithoutShowingButtons() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 5)).applied());
        for (int k : {Qt::Key_Left, Qt::Key_Space, Qt::Key_Right, Qt::Key_End, Qt::Key_Home, Qt::Key_B, Qt::Key_B}) {
            f.key(k);
            QVERIFY(!ov()->chromeVisible());
        }
        f.key(Qt::Key_Left);
        QCOMPARE(page(), 1);
        f.key(Qt::Key_Equal, Qt::ControlModifier);
        f.key(Qt::Key_0, Qt::ControlModifier);
        QVERIFY(!ov()->chromeVisible());
    }

    /// The real timer, not a call of the test: six seconds after the last click, and every click starts them again.
    void aClickShowsTheButtonsForSixSeconds() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        auto* o = ov();
        QCOMPARE(o->chromeTimeoutMs(), 6000);
        reveal();
        QVERIFY(!o->closeButtonRect().isNull());
        QTest::qWait(3000);
        reveal();
        QTest::qWait(4000);   // seven seconds after the first click, four after the second
        QVERIFY(o->chromeVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!o->chromeVisible(), 4000);
        QVERIFY(o->closeButtonRect().isNull());
    }

    void theFirstClickOnlyShowsAndTheSecondPresses() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        auto* o = ov();
        reveal();
        const QPoint next = o->nextButtonRect().center();
        o->chromeTimedOut();
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, next);
        QVERIFY(o->chromeVisible());
        QCOMPARE(page(), 0);
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, next);
        QCOMPARE(page(), 1);
    }

    /// The second press of a double click finds the buttons the first one has shown: it presses none of them. The double click that opened the screen shows none.
    void aDoubleClickPressesNoButtonNobodySaw() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        auto* o = ov();
        reveal();
        const QPoint next = o->nextButtonRect().center(), close = o->closeButtonRect().center();
        o->chromeTimedOut();
        const auto second = [o](const QPoint& at) {
            QMouseEvent e(QEvent::MouseButtonDblClick, QPointF(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(o, &e);
        };
        second(next);
        QVERIFY(!o->chromeVisible());
        QCOMPARE(page(), 0);
        for (const QPoint& at : {next, close}) {
            QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, at);
            second(at);
            QVERIFY(o->chromeVisible());
            QVERIFY(st().slideshow().active());
            QCOMPARE(page(), 0);
            o->chromeTimedOut();
        }
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, next);
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, next);
        second(next);   // on a button that was there, two quick presses are two
        QCOMPARE(page(), 2);
    }

    /// Seen on Windows 10: a dua opened by a double click in the library showed its buttons, the second press came to the new screen as a press of its own.
    void theDoubleClickThatOpensADuaShowsNoButton() {
        startWall();
        f.doubleClickThatOpens(QPoint(600, 400), [this] { QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied()); });
        QVERIFY(ov());
        QVERIFY(!ov()->chromeVisible());
        QTest::qWait(shell::Overlay::kOpenedByPressHoldMs + 100);
        QTest::mouseClick(f.win().windowHandle(), Qt::LeftButton, Qt::NoModifier, QPoint(600, 400));
        QVERIFY(ov()->chromeVisible());
        QCOMPARE(page(), 0);
    }

    void aClickOnABlankPageBringsItBack() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        f.key(Qt::Key_B);
        QVERIFY(st().slideshow().snapshot().blanked);
        QTest::mouseMove(ov(), QPoint(210, 210));
        QVERIFY(st().slideshow().snapshot().blanked);
        QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, QPoint(200, 200));
        QVERIFY(!st().slideshow().snapshot().blanked);
    }

    void clickingTheChromeButtonsCommandsTheState() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        auto* o = ov();
        reveal();
        QVERIFY(o->chromeVisible());
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, o->nextButtonRect().center());
        QCOMPARE(page(), 1);
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, o->prevButtonRect().center());
        QCOMPARE(page(), 0);
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, o->closeButtonRect().center());
        QVERIFY(!st().slideshow().active());
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
    }

    void theDecksNameStaysClearOfEveryButtonAndDoesNotMove() {
        QFile file(QStringLiteral(MITHNAH_CONTENT_DIR "/decks/ramadan-night27.json"));   // a long real name
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString title = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("title")).toString();
        QVERIFY(title.size() > 30);
        startWall();
        content::Deck deck = makeDeck(QStringLiteral("a"), 3);
        deck.title = title;
        QVERIFY(st().openDeck(deck).applied());
        f.key(Qt::Key_End);
        for (const char* size : {"normal", "large", "x-large"}) {
            QVERIFY(f.rt->config().update([size](config::Config& c) { c.textSize = QString::fromLatin1(size); }).ok());
            auto* o = ov();
            for (const QSize& window : {QSize(1280, 720), QSize(1024, 768), QSize(1920, 1080)}) {
                o->resize(window);
                o->chromeTimedOut();
                const QRect hidden = o->deckTitleRect();
                reveal();
                QVERIFY(o->chromeVisible());
                const QRect name = o->deckTitleRect();
                QCOMPARE(name, hidden);
                for (const QRect& button : {o->closeButtonRect(), o->smallerButtonRect(), o->largerButtonRect(), o->prevButtonRect(), o->nextButtonRect()}) {
                    QVERIFY(!button.isNull());
                    QVERIFY2(!name.intersects(button), qPrintable(QStringLiteral("%1 %2").arg(QString::fromLatin1(size)).arg(window.width())));
                }
                QVERIFY2(o->deckTitleFit(title).fits, qPrintable(QStringLiteral("%1 %2").arg(QString::fromLatin1(size)).arg(window.width())));
            }
        }
    }

    /// Finding 2: the ends of a page's lines were under the two arrows. No control stands on the stage, where the page's text is.
    void noControlStandsOnThePage() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        for (const char* textSize : {"normal", "large", "x-large"}) {
            QVERIFY(f.rt->config().update([textSize](config::Config& c) { c.textSize = QString::fromLatin1(textSize); }).ok());
            for (const QSize& window : {QSize(1280, 720), QSize(1024, 768), QSize(1366, 768), QSize(1920, 1080)}) {
                auto* o = ov();
                o->resize(window);
                reveal();
                const QRect stage = o->geometry().stage;
                const QVector<QRect> buttons{o->closeButtonRect(), o->smallerButtonRect(), o->largerButtonRect(), o->prevButtonRect(), o->nextButtonRect()};
                for (int i = 0; i < buttons.size(); ++i) {
                    QVERIFY(!buttons[i].isNull());
                    QVERIFY2(o->rect().contains(buttons[i]) && !buttons[i].intersects(QRect(0, stage.top(), window.width(), stage.height())), qPrintable(QString::number(i)));
                    for (int k = 0; k < i; ++k) QVERIFY(!buttons[i].intersects(buttons[k]));
                }
                QVERIFY(!o->deckTitleRect().intersects(stage));
            }
        }
    }

    /// An own deck's name may have 200 characters: whole, or cut with «…», and clear of every button.
    void anOwnNameOfTwoHundredCharactersIsNeverCutWithoutAMark() {
        const QString title = QStringLiteral("كلمة ").repeated(40).trimmed();
        startWall();
        content::Deck deck = makeDeck(QStringLiteral("a"), 3);
        deck.title = title;
        QVERIFY(st().openDeck(deck).applied());
        f.key(Qt::Key_End);
        QVERIFY(f.rt->config().update([](config::Config& c) { c.textSize = QStringLiteral("x-large"); }).ok());
        auto* o = ov();
        for (const QSize& window : {QSize(1024, 768), QSize(1280, 720)}) {
            o->resize(window);
            const QRect band = o->deckTitleRect();
            const QString shown = o->deckTitleShown(title);
            QVERIFY2(shown == title || (shown.endsWith(QChar(0x2026)) && title.startsWith(shown.left(shown.size() - 1))), qPrintable(shown));
            QVERIFY2(!text::layoutText(shown, text::uiStyle(o->deckTitleFit(title).pixelSize), band.width(), 2).truncated(), qPrintable(shown));
            for (const QRect& button : {o->closeButtonRect(), o->smallerButtonRect(), o->largerButtonRect(), o->prevButtonRect(), o->nextButtonRect()})
                QVERIFY2(!band.intersects(button), qPrintable(QString::number(window.width())));
        }
    }

    // --- font scale --------------------------------------------------------------------------------------------------------------------
    void fontKeysChangeTheScaleRepaginateAndPersist() {
        startWall();
        QVector<double> saved;
        g_wiring.settings->setPersist([&](double s) { saved << s; });
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 5)).applied());
        const int before = st().slideshow().pageCount();
        f.key(Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(g_wiring.settings->fontScale(), 1.15);
        QVERIFY(st().slideshow().pageCount() > before);  // bigger text, more pages: the badge follows
        f.key(Qt::Key_Plus, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(g_wiring.settings->fontScale(), 1.3);
        f.key(Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(g_wiring.settings->fontScale(), 1.15);
        f.key(Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(g_wiring.settings->fontScale(), 1.0);
        QCOMPARE(st().slideshow().pageCount(), before);
        QCOMPARE(saved, (QVector<double>{1.15, 1.3, 1.15, 1.0}));
        for (int i = 0; i < 12; ++i) f.key(Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(g_wiring.settings->fontScale(), 0.7);
        for (int i = 0; i < 20; ++i) f.key(Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(g_wiring.settings->fontScale(), 2.0);
        // the page count and the badge still agree at the extreme size
        QCOMPARE(ov()->badgeText(), slideshow::strings::pageBadge(page(), st().slideshow().pageCount()));
    }

    /// Ruling 901: the step of the settings is the step of the wall's keys, whoever takes it; the open deck is cut again by the change itself and the
    /// phones are told of the size even where the largest text cannot grow any more.
    void aStepOfTheSettingsAloneCutsTheOpenDeckAgain() {
        startWall();
        slideshow::ReadingSettings& reading = *g_wiring.settings;
        QVector<double> saved;
        reading.setPersist([&](double s) { saved << s; });
        QVERIFY(reading.step(1));   // closed: only the size
        QVERIFY(reading.step(0));
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 5)).applied());
        const int before = st().slideshow().pageCount();
        QVERIFY(reading.step(1));
        QCOMPARE(reading.fontScale(), 1.15);
        while (reading.fontScale() < 2.0) {
            const qint64 rev = st().rev();
            QVERIFY(reading.step(1));
            QVERIFY(st().rev() > rev);
        }
        QVERIFY(st().slideshow().pageCount() > before);   // cut again, for twice the size
        const qint64 atTheEnd = st().rev();
        const auto writes = saved.size();
        QVERIFY(!reading.step(1));
        QCOMPARE(st().rev(), atTheEnd);
        QCOMPARE(saved.size(), writes);
        QVERIFY(reading.step(0));
        QCOMPARE(reading.fontScale(), 1.0);
        QCOMPARE(st().slideshow().pageCount(), before);
        QCOMPARE(saved.last(), 1.0);
    }

    void aTextSizeChangeInTheConfigRepaginatesWithoutMovingTheReader() {
        startWall();
        // the data folder is shared by the tests of this file: the size this one starts from is set here, not left by the tests before it
        QVERIFY(f.rt->config().update([](config::Config& c) { c.textSize = QStringLiteral("large"); }).ok());
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 5)).applied());
        f.key(Qt::Key_End);
        const int count = st().slideshow().pageCount();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.textSize = QStringLiteral("x-large"); }).ok());
        QVERIFY(st().slideshow().pageCount() > count);
        QVERIFY(page() < st().slideshow().pageCount());
    }

    // --- session record -----------------------------------------------------------------------------------------------------------------
    void everyPageTurnIsRecordedForCrashResume() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("resume-me"), 5)).applied());
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Left);
        QVERIFY(f.rt->session().flush().ok());
        const auto d = f.rt->session().resume([](const QString& id) -> std::optional<int> { return id == QLatin1String("resume-me") ? std::optional<int>(100) : std::nullopt; });
        QVERIFY(d.point.has_value());
        QCOMPARE(d.point->deckId, QStringLiteral("resume-me"));
        QCOMPARE(d.point->page, 2);
        f.key(Qt::Key_Escape);
        QVERIFY(f.rt->session().flush().ok());
        QVERIFY(!f.rt->session().resume([](const QString&) -> std::optional<int> { return 100; }).point.has_value());
    }

    // --- text coverage -------------------------------------------------------------------------------------------------------------------
    void everyStringHasGlyphsInTheUiFont() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        for (const QString& s : slideshow::strings::all()) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            const text::GlyphStats gs = t.stats();
            QVERIFY2(gs.glyphs > 0, qPrintable(s));
            QVERIFY2(gs.missing == 0, qPrintable(QStringLiteral("missing glyph in: ") + s));
            for (const QString& fam : gs.families) QVERIFY2(fam == QLatin1String("Noto Naskh Arabic"), qPrintable(fam + QStringLiteral(" in ") + s));
        }
    }

    // --- the operator's window (ruling 902) -----------------------------------------------------------------------------------------
    void theOperatorsWindowSaysThePageWholeAndItsButtonsCommandTheState() {
        f.useTwoScreens();
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        QCoreApplication::processEvents();
        QCOMPARE(ov()->window(), static_cast<QWidget*>(&f.win()));
        const auto says = [this] { return f.desk()->shown(); };
        QCOMPARE(says().title, QStringLiteral("دعاء الاختبار"));
        QCOMPARE(says().text, shown());
        f.pressOnDesk(QStringLiteral("next"));
        QCOMPARE(page(), 1);
        QCOMPARE(says().text, shown());
        QCOMPARE(says().headline, ov()->badgeText());
        QVERIFY(f.desk()->textFit().fits);
        f.savePicture(f.desk(), "desk-dua");
        f.savePicture(&f.win(), "wall-dua");
        f.pressOnDesk(QStringLiteral("prev"));
        QCOMPARE(page(), 0);
        const double before = g_wiring.settings->fontScale();
        f.pressOnDesk(QStringLiteral("larger"));
        QVERIFY(g_wiring.settings->fontScale() > before);
        f.pressOnDesk(QStringLiteral("smaller"));
        QCOMPARE(g_wiring.settings->fontScale(), before);
        QVERIFY(says().note.isEmpty());
        QVERIFY(f.desk()->buttonRect(QStringLiteral("show")).isEmpty());
        st().slideshowBlank(true);
        QCoreApplication::processEvents();
        QCOMPARE(says().note, slideshow::strings::screenHidden());
        f.savePicture(f.desk(), "desk-hidden");
        f.pressOnDesk(QStringLiteral("show"));
        QVERIFY(!st().slideshow().blanked());
        QVERIFY2(!ov()->chromeVisible(), "the operator's buttons show none before the worshippers");
        f.pressOnDesk(QStringLiteral("close"));
        QVERIFY(!st().slideshow().active());
        QVERIFY(says().text.isEmpty());
    }

    /// Ruling 901 holds on their screen as it was: a click shows the buttons, the next one presses.
    void aClickOnTheWorshippersScreenWorksAsWithOneScreen() {
        f.useTwoScreens();
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 3)).applied());
        QTest::mouseMove(ov(), QPoint(300, 300));
        QVERIFY(!ov()->chromeVisible());
        reveal();
        QVERIFY(ov()->chromeVisible());
        QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, ov()->nextButtonRect().center());
        QCOMPARE(page(), 1);
    }

    void thePagesAreCutForTheWorshippersScreenAlone() {
        const auto pagesAt = [this](const QSize& wall) {
            f.rt.reset();
            f.useTwoScreens({1366, 0, wall.width(), wall.height()}, {0, 0, 1366, 768});
            startWall();
            if (!st().openDeck(makeDeck(QStringLiteral("a"), 6)).applied()) return QVector<Page>();
            QCoreApplication::processEvents();
            QVector<Page> pages;
            for (int i = 0; i < st().slideshow().pageCount(); ++i) pages.append(*st().slideshow().pageAt(i));
            return pages;
        };
        for (const QSize wall : {QSize(1024, 768), QSize(1920, 1080)}) {
            const QVector<Page> pages = pagesAt(wall);
            QVERIFY(!pages.isEmpty());
            QCOMPARE(pages, slideshow::TextPaginator::paginateWith(makeDeck(QStringLiteral("a"), 6), slideshow::readingGeometry(wall, f.rt->theme().textScale(), 1.0)));
        }
    }

    /// Ruling 902: another projector while a dua is before the worshippers: the pages are cut again for its size, and the passage they were reading stays.
    void anotherProjectorCutsThePagesAgainAndKeepsThePassage() {
        f.useTwoScreens();
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 6)).applied());
        st().slideshowGoto(st().slideshow().pageCount() / 2);
        const int slide = st().slideshow().currentPage()->slideIndex, pages = st().slideshow().pageCount();
        for (const QSize wall : {QSize(1920, 1080), QSize(1280, 720)}) {   // the second: the projector is gone and the wall is back on the laptop
            if (wall.width() == 1920) f.useTwoScreens({1280, 0, 1920, 1080});
            else f.screens.resize(1);
            QSignalSpy changed(&f.win(), &shell::MainWindow::screensChanged);
            f.win().screensNoted();
            QTRY_COMPARE_WITH_TIMEOUT(changed.count(), 1, 5000);
            QCOMPARE(f.win().size(), wall);
            const QVector<Page> cut = slideshow::TextPaginator::paginateWith(makeDeck(QStringLiteral("a"), 6), slideshow::readingGeometry(wall, f.rt->theme().textScale(), 1.0));
            QTRY_COMPARE(st().slideshow().pageCount(), cut.size());
            if (wall.width() == 1920) QVERIFY(cut.size() != pages);
            QCOMPARE(st().slideshow().currentPage()->slideIndex, slide);
            QCOMPARE(*st().slideshow().currentPage(), cut.at(st().slideshow().page()));
            QVERIFY(ov());
            QCOMPARE(ov()->size(), wall);
        }
    }

    /// Ruling 701: a held Space is one page; the arrow keeps its fast paging (a guard). Before the change: six pages.
    void aHeldSpaceIsOnePage() {
        startWall();
        QVERIFY(st().openDeck(makeDeck(QStringLiteral("a"), 9)).applied());
        QVERIFY(ov());
        f.hold(Qt::Key_Space);
        QCOMPARE(page(), 1);
        f.hold(Qt::Key_Left, 2);
        QCOMPARE(page(), 4);
    }
};

QTEST_MAIN(TestSlideshowUi)
#include "test_slideshow_ui.moc"
