// The library screen over a real AppRuntime on the offscreen platform (work order 4-3). Keys go through the window (the real router).
#include <QFile>

#include <cstdlib>
#include <memory>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QTest>

#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "events/occasion.h"
#include "hijri/hijri_calendar.h"
#include "library/library_dialogs.h"
#include "library/library_overlay.h"
#include "library/library_wiring.h"
#include "library/strings_ar.h"
#include "library/today_dua.h"
#include "library/ui_prefs.h"
#include "pack_test_util.h"
#include "shell_fixture.h"
#include "slideshow/resumed_deck.h"
#include "slideshow/slideshow_overlay.h"
#include "slideshow/slideshow_wiring.h"
#include "slideshow/strings_ar.h"
#include "storage/memory_file_ops.h"
#include "text/arabic_digits.h"
#include "text/fit.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/theme_controller.h"
#include "theme/tokens.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "shell/strings_ar.h"

using namespace mithnah;
using library::LibraryOverlay;
using packtest::TestDeck;
using testutil::ShellFixture;

namespace {

QString g_contentDir;
library::LibraryWiring g_wiring;
slideshow::SlideshowWiring g_slides;
void wireSlides(shell::FeatureHost& host) { g_slides = slideshow::wireSlideshow(host); }
void wire(shell::FeatureHost& host) {
    library::ContentPaths p;
    p.dir = g_contentDir;
    g_wiring = library::wireLibrary(host, p);
}

TestDeck mk(const QString& id, const QString& title, const QString& cat = QStringLiteral("dua")) {
    TestDeck d;
    d.id = id;
    d.category = cat;
    d.title = title;
    d.raw = packtest::deckJson(id, cat, title, {QStringLiteral("نص ") + id, QStringLiteral("نص ثانٍ ") + id});
    return d;
}

QByteArray packBytes(const QStringList& omit = {}) {
    QVector<TestDeck> decks = {mk(QStringLiteral("kumayl"), QStringLiteral("دعاء كُميل")),
                               mk(QStringLiteral("iftitah"), QStringLiteral("دعاء الافتتاح")),
                               mk(QStringLiteral("nudbah"), QStringLiteral("دعاء الندبة")),
                               mk(QStringLiteral("sabah"), QStringLiteral("دعاء الصباح")),
                               mk(QStringLiteral("ashura"), QStringLiteral("زيارة عاشوراء"), QStringLiteral("ziyarah")),
                               mk(QStringLiteral("warith"), QStringLiteral("زيارة وارث"), QStringLiteral("ziyarah")),
                               mk(QStringLiteral("fajr-taqib"), QStringLiteral("تعقيب الفجر"), QStringLiteral("taqib"))};
    for (int i = 1; i <= 10; ++i) decks.append(mk(QStringLiteral("d%1").arg(i, 2, 10, QLatin1Char('0')), QStringLiteral("دعاء رقم %1").arg(i)));
    QVector<TestDeck> kept;
    for (const TestDeck& d : decks)
        if (!omit.contains(d.id)) kept.append(d);
    return packtest::build(kept);
}

void writeFile(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(bytes);
}

QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

}  // namespace

class TestLibraryUi : public QObject {
    Q_OBJECT
    std::unique_ptr<time::TimeSource> ts_;   // declared before the fixture: it goes after the runtime that points to it
    std::unique_ptr<time::MemoryTimeStore> tsStore_;
    ShellFixture f;
    QTemporaryDir contentDir;

    void makeContent(const QStringList& omit = {}) {
        g_contentDir = contentDir.path();
        writeFile(g_contentDir + QStringLiteral("/content.pack"), packBytes(omit));
        for (const char* n : {"events.json", "auto-content.json", "aliases.json"})
            writeFile(g_contentDir + QStringLiteral("/data/") + QString::fromLatin1(n),
                      readFile(QStringLiteral(MITHNAH_SOURCE_ROOT "/content/data/") + QString::fromLatin1(n)));
    }
    void startWall(const QStringList& omit = {}, bool loadNow = true) {
        makeContent(omit);
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        if (QTest::currentTestFailed()) return;
        if (loadNow) g_wiring.service->ensureLoaded();
    }
    library::LibraryService& svc() { return *g_wiring.service; }
    LibraryOverlay* lib() { return qobject_cast<LibraryOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kLibrary))); }
    appstate::AppState& st() { return f.rt->state(); }
    QString dataPath(const QString& n) { return f.dir.path() + QLatin1Char('/') + n; }
    void typeText(const QString& s) {
        for (const QChar c : s) f.keyText(0, QString(c));
    }
    void openLib() {
        f.key(Qt::Key_F4);
        QVERIFY(lib());
    }

    /// A deck open on page 1, written to the session file, then a restart `afterMs` later: the deck comes back on its page (the wiring reopens it when the library has
    /// loaded). Returns with the new run started and the library not yet loaded, so that a test can still set what the wiring reads at that moment.
    enum class WallTime { Trusted, Warning, NoSource };
    /// What the wall's time source says at the start (the resume reads it when the library has loaded): a trusted one, one with a warning (the date is older than the
    /// build: Unset), or none at all (the wall's own «no clock» line; FeatureHost::timeTrust() says Trusted then, and the resume must not).
    void useTime(WallTime kind) {
        ts_.reset();
        if (kind == WallTime::NoSource) return;
        common::Result<time::Zone> zone = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
        QVERIFY(zone.ok());
        common::CivilDateTime build;
        build.date = common::CivilDate{kind == WallTime::Trusted ? 2025 : 2031, 1, 1};   // the fixture's clock is in October 2025
        tsStore_ = std::make_unique<time::MemoryTimeStore>();
        ts_ = std::make_unique<time::TimeSource>(f.clock, std::move(zone).value(), common::utcMsFromUtcFields(build), *tsStore_);
        QCOMPARE(time::trustOf(ts_->read().warnings) == time::TimeTrust::Trusted, kind == WallTime::Trusted);
        f.rt->host().setTimeSource(ts_.get());   // the library loads on the first paint, after this line
    }
    void restartWithADeckOpen(std::int64_t afterMs, WallTime wallTime = WallTime::Trusted) {
        startWall();
        QVERIFY(svc().open(svc().rows(0, QStringLiteral("رقم 3")).first()).ok());
        st().slideshowNext();
        QCOMPARE(st().slideshow().page(), 1);
        QVERIFY(f.rt->session().flush().ok());
        f.rt.reset();                 // "crash": no clean close of the deck
        f.clock.advanceMs(afterMs);
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        useTime(wallTime);
    }
    slideshow::SlideshowOverlay* deckScreen() { return qobject_cast<slideshow::SlideshowOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kSlideshow))); }
    /// What the session file still says (the place), read as the next start would read it.
    session::ResumeDecision storedPlace() {
        return f.rt->session().resume([this](const QString& id) -> std::optional<int> { return svc().pageCountById(id); });
    }

private slots:
    void init() {
        f.rt.reset();
        f.screens.clear();
        ts_.reset();
        f.clock.setUtc(common::UtcMs{1760000000000LL});
        QDir(f.dir.path()).removeRecursively();   // every test starts from an empty data folder
        QDir().mkpath(f.dir.path());
        QDir(contentDir.path()).removeRecursively();
        QDir().mkpath(contentDir.path());
    }

    // --- prefs file -----------------------------------------------------------------------------------------------------------------
    void theUnavailableScreenSaysWhatToDoNext() {   // ruling 155
        const QString t = library::strings::libraryUnavailable();
        QVERIFY2(t.contains(QStringLiteral("أعد تشغيل التطبيق")), qPrintable(t));
        QVERIFY(t.size() < 70);   // one centred line at 1280x720
    }

    void prefsParseIsTotalAndCapped() {
        using library::UiPrefs;
        QCOMPARE(library::parsePrefs(QByteArray("garbage")), UiPrefs());
        QCOMPARE(library::parsePrefs(QByteArray("[1,2]")), UiPrefs());
        QJsonArray favs, rec;
        for (int i = 0; i < 80; ++i) favs.append(QStringLiteral("dua:f%1").arg(i));
        for (int i = 0; i < 30; ++i) rec.append(QStringLiteral("dua:r%1").arg(i));
        favs.append(5);                          // wrong type dropped
        favs.append(QStringLiteral("nocolon"));  // not a key
        QJsonObject o{{"schema", 1}, {"favourites", favs}, {"recents", rec}, {"slideshowFontScale", 9.0}};
        int schema = 0;
        const UiPrefs p = library::parsePrefs(QJsonDocument(o).toJson(), &schema);
        QCOMPARE(schema, 1);
        QCOMPARE(p.favourites.size(), library::kMaxFavourites);
        QCOMPARE(p.recents.size(), library::kMaxRecents);
        QCOMPARE(p.fontScale, 2.0);
        QCOMPARE(library::parsePrefs(QByteArray("{\"schema\":1,\"slideshowFontScale\":0.1}")).fontScale, 0.7);
        UiPrefs rt;
        rt.favourites = QStringList{QStringLiteral("dua:a"), QStringLiteral("ziyarah:b")};
        rt.recents = QStringList{QStringLiteral("dua:c")};
        rt.fontScale = 1.15;
        QCOMPARE(library::parsePrefs(library::serializePrefs(rt)), rt);
        QCOMPARE(library::judgePrefs(QByteArray("{")), storage::Verdict::Corrupt);
        QCOMPARE(library::judgePrefs(QByteArray("{\"schema\":2}")), storage::Verdict::KeepUntouched);
        QCOMPARE(library::judgePrefs(library::serializePrefs(rt)), storage::Verdict::Intact);
    }

    // Ruling 77 (the same rule as 60): a stuck last-good copy never stops a favourite or a font size from being saved.
    void prefsAreSavedWhenOnlyTheLastGoodCopyIsStuck() {
        using storage::MemoryFileOps;
        const QString path = QStringLiteral("/data/ui-prefs.json");
        for (const bool unreadable : {true, false}) {
            for (const char* errorCode : {storage::kErrTransient, storage::kErrIo}) {
                MemoryFileOps fs;
                fs.putDurable(QStringLiteral("/data/.keep"), QByteArray());
                storage::DurableFiles files(fs);
                library::PrefsStore a(files, path);
                QVERIFY(a.load().ok());
                QVERIFY(a.update([](library::UiPrefs& p) { p.favourites = QStringList{QStringLiteral("dua:a")}; }).ok());
                QVERIFY(a.update([](library::UiPrefs& p) { p.favourites = QStringList{QStringLiteral("dua:b")}; }).ok());
                QCOMPARE(a.lastGoodIssue(), QString());
                const QString lastGood = path + QStringLiteral(".last-good");
                if (unreadable) fs.injectFailure(MemoryFileOps::Op::ReadAll, lastGood, errorCode, 100000);
                fs.injectFailure(MemoryFileOps::Op::Replace, lastGood, errorCode, 100000);
                library::PrefsStore b(files, path);
                QVERIFY(b.load().ok());
                QVERIFY(!b.readOnly());
                const common::Status s = b.update([](library::UiPrefs& p) { p.favourites = QStringList{QStringLiteral("dua:c")}; });
                QVERIFY2(s.ok(), "a stuck last-good must not refuse the save");
                QCOMPARE(b.lastGoodIssue(), QString::fromLatin1(errorCode));
                fs.clearFailures();
                library::PrefsStore c(files, path);
                QVERIFY(c.load().ok());
                QCOMPARE(c.prefs().favourites, QStringList{QStringLiteral("dua:c")});   // the main file holds the new state
                QVERIFY(c.update([](library::UiPrefs& p) { p.fontScale = 1.2; }).ok());
                QCOMPARE(c.lastGoodIssue(), QString());                                 // and the next save repairs the second copy
            }
        }
    }

    // The wall's maghrib reaches the library's own today's-dua source (it was out of reach before: the source is private to the service).
    void maghribProviderReachesTheOwnTodaySourceBeforeAndAfterTheLoad() {
        startWall(QStringList{}, false);
        int calls = 0;
        svc().setMaghribProvider([&calls]() -> std::optional<common::UtcMs> {
            ++calls;
            return std::nullopt;
        });
        svc().ensureLoaded();   // the source is made now and gets the provider that was set before it existed
        QVERIFY(f.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        (void)svc().todaysDua();
        QVERIFY2(calls > 0, "the source asked the provider for the wall's maghrib");
        const int before = calls;
        svc().setMaghribProvider([&calls]() -> std::optional<common::UtcMs> {
            calls += 100;   // replaced once the source exists: the new one is used
            return std::nullopt;
        });
        (void)svc().todaysDua();
        QVERIFY(calls >= before + 100);
    }

    // --- listing and keys ---------------------------------------------------------------------------------------------------------------
    void f4OpensLibraryAndListsTabs() {
        startWall();
        openLib();
        QCOMPARE(lib()->tab(), 0);
        QCOMPARE(lib()->deckRowCount(), 14);   // 4 named duas + 10 numbered
        lib()->setTab(1);
        QCOMPARE(lib()->shownTitles(), (QStringList{QStringLiteral("زيارة عاشوراء"), QStringLiteral("زيارة وارث")}));
        lib()->setTab(2);
        QCOMPARE(lib()->deckRowCount(), 1);
        // F4 again closes it
        f.key(Qt::Key_F4);
        QVERIFY(!lib());
    }
    void leftIsNextTabRightIsPrevious() {
        startWall();
        openLib();
        f.key(Qt::Key_Left);
        QCOMPARE(lib()->tab(), 1);
        f.key(Qt::Key_Left);
        QCOMPARE(lib()->tab(), 2);
        f.key(Qt::Key_Left);
        QCOMPARE(lib()->tab(), 2);   // no wrap
        f.key(Qt::Key_Right);
        QCOMPARE(lib()->tab(), 1);
        f.key(Qt::Key_Right);
        f.key(Qt::Key_Right);
        QCOMPARE(lib()->tab(), 0);
    }
    void arrowsMoveSelectionHomeEnd() {
        startWall();
        openLib();
        QCOMPARE(lib()->selectedRow(), 0);
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Down);
        QCOMPARE(lib()->selectedRow(), 2);
        f.key(Qt::Key_Up);
        QCOMPARE(lib()->selectedRow(), 1);
        f.key(Qt::Key_End);
        QCOMPARE(lib()->selectedRow(), lib()->deckRowCount() - 1);
        f.key(Qt::Key_Home);
        QCOMPARE(lib()->selectedRow(), 0);
        f.key(Qt::Key_Up);
        QCOMPARE(lib()->selectedRow(), 0);
    }
    /// D19 (addendum section 4.1, proposal B): the selected row is filled with primaryDeep (a thick bar at its right marks the selection, 1.0.6), so its star and page
    /// count read at textSecondary (test_app_theme holds it at 7:1 on that fill; textMuted is the same soft colour now).
    void theSelectedRowReadsOnItsFill() {
        startWall();
        openLib();
        QCOMPARE(lib()->selectedRow(), 0);
        const QImage img = lib()->grab().toImage();
        const theme::Palette& pal = f.rt->host().theme.palette();
        const QRect row = lib()->rowRect(0);
        const auto sameColour = [](QRgb a, const QColor& b, int tol) {
            return std::abs(qRed(a) - b.red()) <= tol && std::abs(qGreen(a) - b.green()) <= tol && std::abs(qBlue(a) - b.blue()) <= tol;
        };
        const QPoint fillAt(row.center().x(), row.top() + 3 + 8);   // near the row's top, above the line of text
        QVERIFY2(sameColour(img.pixel(fillAt), pal.primaryDeep, 3), qPrintable(QColor(img.pixel(fillAt)).name()));
        int secondary = 0;
        for (int y = row.top() + 6; y < row.bottom() - 6; ++y)
            for (int x = row.left() + 6; x < row.right() - 6; ++x)
                if (sameColour(img.pixel(x, y), pal.textSecondary, 2)) ++secondary;
        QVERIFY2(secondary > 0, "the star or the page count in textSecondary");
    }
    void escClosesLibrary() {
        startWall();
        openLib();
        f.key(Qt::Key_Escape);
        QVERIFY(!lib());
    }

    // --- search ------------------------------------------------------------------------------------------------------------------------
    void searchIsDebouncedAndFolded() {
        startWall();
        openLib();
        f.key(Qt::Key_Slash);
        QVERIFY(lib()->searchEdit()->hasFocus());
        QCOMPARE(lib()->searchDebounceMs(), 150);
        QCOMPARE(lib()->searchEdit()->text(), QString());   // the slash itself is a command, not text
        typeText(QStringLiteral("كميل"));                    // the title has a kasra on the mim
        QCOMPARE(lib()->searchEdit()->text(), QStringLiteral("كميل"));
        QVERIFY(lib()->searchPending());
        QCOMPARE(lib()->appliedQuery(), QString());          // nothing applied before the debounce fires
        QCOMPARE(lib()->deckRowCount(), 14);
        QTRY_VERIFY_WITH_TIMEOUT(!lib()->searchPending(), 1000);
        QCOMPARE(lib()->appliedQuery(), QStringLiteral("كميل"));
        QCOMPARE(lib()->shownTitles(), QStringList{QStringLiteral("دعاء كُميل")});
        lib()->searchEdit()->clear();
        lib()->flushSearch();
        QCOMPARE(lib()->deckRowCount(), 14);
    }
    void searchOnlyInTheCurrentTab() {
        startWall();
        openLib();
        lib()->searchEdit()->setText(QStringLiteral("عاشوراء"));
        lib()->flushSearch();
        QCOMPARE(lib()->deckRowCount(), 0);   // it is a ziyarah; the duas tab shows nothing
        lib()->setTab(1);
        QCOMPARE(lib()->shownTitles(), QStringList{QStringLiteral("زيارة عاشوراء")});
    }
    void letterTypedInListStartsASearchAndEscClearsFirst() {
        startWall();
        openLib();
        f.keyText(0, QStringLiteral("د"));   // a printable key with nothing focused
        QVERIFY(lib()->searchEdit()->hasFocus());
        QCOMPARE(lib()->searchEdit()->text(), QStringLiteral("د"));
        lib()->flushSearch();
        f.key(Qt::Key_Escape);   // first Esc: the text goes, the screen stays
        QVERIFY(lib());
        QCOMPARE(lib()->searchEdit()->text(), QString());
        QCOMPARE(lib()->appliedQuery(), QString());
        f.key(Qt::Key_Escape);   // second Esc: closes
        QVERIFY(!lib());
    }
    void spaceAndLettersInSearchNeverReachTheWall() {
        startWall();
        openLib();
        f.key(Qt::Key_Slash);
        f.keyText(Qt::Key_Space, QStringLiteral(" "));
        f.keyText(Qt::Key_B, QStringLiteral("b"));
        QCOMPARE(lib()->searchEdit()->text(), QStringLiteral(" b"));
        QVERIFY(!st().slideshow().active());
    }
    void downFromSearchMovesToList() {
        startWall();
        openLib();
        f.key(Qt::Key_Slash);
        f.key(Qt::Key_Down);
        QVERIFY(!lib()->searchEdit()->hasFocus());
        f.key(Qt::Key_Down);
        QCOMPARE(lib()->selectedRow(), 1);
    }

    // --- open, recents, favourites -----------------------------------------------------------------------------------------------------------
    void enterOpensTheDeckAndClosesTheLibrary() {
        startWall();
        openLib();
        f.key(Qt::Key_Return);
        QVERIFY(st().slideshow().active());
        QVERIFY(!lib());
        QVERIFY(!st().slideshow().snapshot().deck.id.isEmpty());
    }
    void recentsKeepEightMostRecentFirst() {
        startWall();
        for (int i = 1; i <= 10; ++i) {
            const auto row = svc().rows(0, QStringLiteral("رقم %1").arg(i));
            QVERIFY(!row.isEmpty());
            QVERIFY(svc().open(row.first()).ok());
            st().slideshowClose();
        }
        QCOMPARE(svc().prefs().recents.size(), library::kMaxRecents);
        QCOMPARE(svc().recentRows().size(), library::kMaxRecents);
        QCOMPARE(svc().recentRows().first().entry.title, QStringLiteral("دعاء رقم 10"));
        // reopening an older one moves it to the front without a duplicate
        const auto again = svc().rows(0, QStringLiteral("رقم 5"));
        QVERIFY(svc().open(again.first()).ok());
        st().slideshowClose();
        QCOMPARE(svc().recentRows().first().entry.title, QStringLiteral("دعاء رقم 5"));
        QCOMPARE(svc().recentRows().size(), library::kMaxRecents);
        // persisted
        const QByteArray disk = readFile(dataPath(QStringLiteral("ui-prefs.json")));
        QCOMPARE(library::parsePrefs(disk).recents, svc().prefs().recents);
    }
    void recentsAndFavouritesSectionsShowAboveAll() {
        startWall();
        const auto r = svc().rows(0, QStringLiteral("رقم 3"));
        QVERIFY(svc().open(r.first()).ok());
        st().slideshowClose();
        QVERIFY(svc().toggleFavourite(svc().rows(0, QStringLiteral("الندبة")).first()).ok());
        openLib();
        const QStringList withHeaders = lib()->shownTitles(true);
        QCOMPARE(withHeaders.first(), library::strings::sectionFavourites());
        QCOMPARE(withHeaders.at(1), QStringLiteral("دعاء الندبة"));
        QCOMPARE(withHeaders.at(2), library::strings::sectionRecents());
        QCOMPARE(withHeaders.at(3), QStringLiteral("دعاء رقم 3"));
        QCOMPARE(withHeaders.at(4), library::strings::sectionAll());
        QCOMPARE(lib()->deckRowCount(), 2 + 14);   // the two shortcuts, then every duas row
        // searching shows one flat list
        lib()->searchEdit()->setText(QStringLiteral("رقم"));
        lib()->flushSearch();
        QVERIFY(!lib()->shownTitles(true).contains(library::strings::sectionFavourites()));
    }
    void ctrlDTogglesFavouriteAndPersists() {
        startWall();
        openLib();
        const QString first = lib()->rowAt(0)->entry.title;
        f.key(Qt::Key_D, Qt::ControlModifier);
        QVERIFY(svc().isFavourite(*lib()->rowAt(0)));
        QCOMPARE(lib()->shownTitles().first(), first);   // it also shows in the favourites section, on top
        QVERIFY(readFile(dataPath(QStringLiteral("ui-prefs.json"))).contains("favourites"));
        QCOMPARE(library::parsePrefs(readFile(dataPath(QStringLiteral("ui-prefs.json")))).favourites.size(), 1);
        f.key(Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(svc().prefs().favourites.size(), 0);
    }
    void favouritesScreenListsFavouritesOfEveryTab() {
        startWall();
        QVERIFY(svc().toggleFavourite(svc().rows(0, QStringLiteral("الندبة")).first()).ok());
        QVERIFY(svc().toggleFavourite(svc().rows(1, QStringLiteral("وارث")).first()).ok());
        f.ov().open(QString::fromLatin1(shell::ids::kFavourites));
        auto* fav = qobject_cast<LibraryOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kFavourites)));
        QVERIFY(fav);
        QVERIFY(fav->favouritesOnly());
        QCOMPARE(fav->shownTitles(), (QStringList{QStringLiteral("زيارة وارث"), QStringLiteral("دعاء الندبة")}));   // newest first
    }
    void favouriteOfDeletedItemDisappears() {
        startWall();
        auto r = svc().addCustom(0, QStringLiteral("دعائي"), QString(), QStringLiteral("نص"));
        QVERIFY(r.ok());
        QVERIFY(svc().toggleFavourite(svc().rows(0, QStringLiteral("دعائي")).first()).ok());
        QCOMPARE(svc().favouriteRows().size(), 1);
        QVERIFY(svc().removeCustom(0, r.value().id).ok());
        QCOMPARE(svc().favouriteRows().size(), 0);
        QCOMPARE(svc().prefs().favourites.size(), 0);
    }

    // --- the operator's own items -----------------------------------------------------------------------------------------------------------
    // --- ruling 146: the idle close ---------------------------------------------------------------------------------------------------------
    void theEditorWithTypedTextIsNotIdleClosedAndSaysSoOneWithoutTextIs() {
        startWall();
        openLib();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        QVERIFY(!ed->hasUnsavedText());
        ed->titleEdit()->setText(QStringLiteral("نصف مكتوب"));
        QVERIFY(ed->hasUnsavedText());
        QVERIFY(ed->idleCloseBlocked());
        QVERIFY(library::strings::notSavedYet().size() < 20);
        now = 11 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().find(QStringLiteral("library.editor")), "typed text keeps the editor open");
        QVERIFY2(lib(), "and the screen under it, whose save function the editor calls");
        now = 3 * 60 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().find(QStringLiteral("library.editor")), "all night");
        QVERIFY(svc().custom().items(content::CustomTab::Duas).isEmpty());   // and nothing was saved behind the operator's back
        // the text is deleted again: nothing is at stake, the next check closes it, and the library under it
        ed->titleEdit()->clear();
        QVERIFY(!ed->idleCloseBlocked());
        now += 61 * 1000;
        f.ov().idleCheck();
        QVERIFY(!f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(!lib());
    }
    void editingAnExistingItemCountsOnlyChangedTextAsUnsaved() {
        startWall();
        QVERIFY(svc().addCustom(0, QStringLiteral("دعائي"), QString(), QStringLiteral("نص")).ok());
        openLib();
        f.key(Qt::Key_E, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        QVERIFY2(!ed->hasUnsavedText(), "the pre-filled fields are not typed text");
        ed->bodyEdit()->setPlainText(QStringLiteral("نص جديد"));
        QVERIFY(ed->hasUnsavedText());
        ed->bodyEdit()->setPlainText(QStringLiteral("نص"));
        QVERIFY(!ed->hasUnsavedText());
    }
    void anIdleLibraryClosesAfterTenMinutesAndKeepsItsPrefs() {
        startWall();
        openLib();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        QVERIFY(svc().toggleFavourite(svc().rows(0, QString()).first()).ok());   // saved at once, as every change is
        const QStringList favs = svc().prefs().favourites;
        now = 9 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY(lib());
        now = 11 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY(!f.ov().find(QString::fromLatin1(shell::ids::kLibrary)));
        QCOMPARE(svc().prefs().favourites, favs);
    }

    void customAddEditDeleteThroughTheScreen() {
        startWall();
        openLib();
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        QVERIFY(!ed->canSave());                 // empty
        QVERIFY(!ed->submit());
        ed->titleEdit()->setText(QStringLiteral("دعائي الخاص"));
        ed->bodyEdit()->setPlainText(QStringLiteral("اللهم صل على محمد وآل محمد"));
        QVERIFY(ed->canSave());
        QTest::keyClick(ed->bodyEdit(), Qt::Key_Return, Qt::ControlModifier);   // Ctrl+Enter saves
        QVERIFY(!f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(lib());                                                          // the library is still there
        QCOMPARE(svc().custom().items(content::CustomTab::Duas).size(), 1);
        QCOMPARE(lib()->shownTitles(true).first(), library::strings::sectionOwn());
        QCOMPARE(lib()->shownTitles().first(), QStringLiteral("دعائي الخاص"));
        QVERIFY(readFile(dataPath(QStringLiteral("custom-content.json"))).contains("custom:"));

        // edit with Ctrl+E (F2 belongs to the shell's menu): the fields come pre-filled
        QCOMPARE(lib()->selectedRow(), 0);
        f.key(Qt::Key_E, Qt::ControlModifier);
        ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        QCOMPARE(ed->titleEdit()->text(), QStringLiteral("دعائي الخاص"));
        ed->titleEdit()->setText(QStringLiteral("دعائي المعدّل"));
        QVERIFY(ed->submit());
        QCOMPARE(lib()->shownTitles().first(), QStringLiteral("دعائي المعدّل"));
        QCOMPARE(svc().custom().items(content::CustomTab::Duas).size(), 1);

        // delete: asks first, the safe button is selected, Esc closes only the question
        f.key(Qt::Key_Delete);
        auto* c = qobject_cast<library::ConfirmOverlay*>(f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(c);
        QVERIFY(!c->confirmSelected());
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(lib());
        QCOMPARE(svc().custom().items(content::CustomTab::Duas).size(), 1);
        f.key(Qt::Key_Delete);
        f.key(Qt::Key_Return);   // Enter on the default = cancel
        QVERIFY(!f.ov().find(QStringLiteral("library.confirm")));
        QCOMPARE(svc().custom().items(content::CustomTab::Duas).size(), 1);
        f.key(Qt::Key_Delete);
        f.key(Qt::Key_Left);     // select the delete button (right-to-left: it is on the left)
        c = qobject_cast<library::ConfirmOverlay*>(f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(c && c->confirmSelected());
        f.key(Qt::Key_Return);
        QCOMPARE(svc().custom().items(content::CustomTab::Duas).size(), 0);
        QVERIFY(lib());
        QCOMPARE(lib()->deckRowCount(), 14);
    }
    void escInEditorClosesOnlyTheEditor() {
        startWall();
        openLib();
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        f.key(Qt::Key_Escape);   // nothing typed: nothing to lose
        QVERIFY(!f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(lib());   // old defect 10: Esc used to close the whole picker and lose the draft
    }
    void escInEditorWithTypedTextAsksAndTheDefaultAnswerKeepsTheText() {   // ruling 167
        startWall();
        openLib();
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        ed->bodyEdit()->setPlainText(QStringLiteral("مسودة طويلة"));
        f.key(Qt::Key_Escape);
        auto* c = qobject_cast<library::ConfirmOverlay*>(f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY2(c, "a question is asked");
        QVERIFY2(!c->confirmSelected(), "the default answer is no");
        QVERIFY(f.ov().find(QStringLiteral("library.editor")));
        f.key(Qt::Key_Return);   // Enter on the default: no
        QVERIFY(!f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(f.ov().find(QStringLiteral("library.editor")));
        QCOMPARE(ed->bodyEdit()->toPlainText(), QStringLiteral("مسودة طويلة"));
        f.key(Qt::Key_Escape);   // asked again; Esc answers the question (no), the editor stays
        QVERIFY(f.ov().find(QStringLiteral("library.confirm")));
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(f.ov().find(QStringLiteral("library.editor")));
        f.key(Qt::Key_Escape);   // and the deliberate yes
        f.key(Qt::Key_Left);
        c = qobject_cast<library::ConfirmOverlay*>(f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(c && c->confirmSelected());
        f.key(Qt::Key_Return);
        QVERIFY(!f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(!f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(lib());
        QVERIFY(svc().custom().items(content::CustomTab::Duas).isEmpty());
    }
    void aSavedEditorClosesWithoutAskingAndTheBodyIsRightToLeft() {   // ruling 167, 153
        startWall();
        openLib();
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        const QTextOption opt = ed->bodyEdit()->document()->defaultTextOption();
        QCOMPARE(opt.textDirection(), Qt::RightToLeft);
        QVERIFY(opt.alignment() & Qt::AlignRight);
        ed->titleEdit()->setText(QStringLiteral("عنوان"));
        ed->bodyEdit()->setPlainText(QStringLiteral("نص"));
        QVERIFY(ed->submit());
        QVERIFY(!f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(!f.ov().find(QStringLiteral("library.editor")));
        QCOMPARE(svc().custom().items(content::CustomTab::Duas).size(), 1);
    }
    void editorRefusesOverLimitAndShowsCounter() {
        startWall();
        openLib();
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        ed->titleEdit()->setText(QStringLiteral("عنوان"));
        ed->bodyEdit()->setPlainText(QString(content::kBodyMax + 1, QLatin1Char('x')));
        QVERIFY(!ed->canSave());
        QVERIFY(!ed->submit());
        QVERIFY(ed->statusLine().contains(QStringLiteral("طويل")));
        // UX-D1: and what to do about it, under the counter; the person mends it here, so no support lines
        const errors::ErrorInfo tooLong = errors::describe(std::string(content::kErrBodyTooLong));
        QVERIFY2(ed->statusLine().contains(tooLong.hint), qPrintable(ed->statusLine()));
        QVERIFY(ed->statusHasHint());
        ed->bodyEdit()->setPlainText(QString(library::kBodyWarnAt, QLatin1Char('x')));
        QVERIFY(ed->canSave());
        QVERIFY(ed->statusLine().contains(text::arabicIndicNumber(library::kBodyWarnAt)));
    }
    /// UX-D1: a refused save says its title and hint in the dialog (the old line was the title alone), and whom to call where the person cannot mend it. At the three window
    /// sizes and the three text sizes the card stays inside the window, the status above the buttons and the whole of the error in its box.
    void aRefusedSaveSaysWhatToDoAndFitsAtEveryWindowAndTextSize() {
        const QString contact = QStringLiteral("0770 123 4567");
        struct Case {
            const char* code;
            bool call;
        };
        for (const Case c : {Case{content::kErrTabFull, false}, Case{"storage.io", true}}) {
            for (const char* textSize : {"normal", "large", "x-large"}) {
                for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                    theme::ThemeController theme;
                    theme.setTextSize(QString::fromLatin1(textSize));
                    QWidget host;
                    host.resize(size);
                    const std::string code = c.code;
                    auto* ed = new library::CustomEditorOverlay(&theme, 0, nullptr, [code](const QString&, const QString&, const QString&) { return common::Status::failure(code, "refused"); },
                                                                &host);
                    ed->setSupportContact(contact);
                    ed->setGeometry(QRect(QPoint(0, 0), size));
                    host.show();
                    ed->show();
                    ed->titleEdit()->setText(QStringLiteral("عنوان"));
                    ed->bodyEdit()->setPlainText(QStringLiteral("نص"));
                    QVERIFY(!ed->submit());
                    const QString where = QStringLiteral("%1 %2x%3 %4").arg(QLatin1String(c.code), QString::number(size.width()), QString::number(size.height()), QLatin1String(textSize));
                    const errors::ErrorInfo info = errors::describe(code);
                    QVERIFY2(ed->statusLine().contains(info.title) && ed->statusLine().contains(info.hint), qPrintable(where + QStringLiteral(": ") + ed->statusLine()));
                    QCOMPARE(ed->statusLine().contains(shell::strings::supportContactLine(contact)), c.call);
                    QVERIFY2(ed->statusHasHint(), qPrintable(where));
                    // the title always stays; the rest leaves from the end only where the body field would fall under its floor (ruling 814's manner). By the arithmetic of
                    // the layout it all fits at normal size (the longest, with the support lines, at 1280x720 needs about 620 of 707 pixels), and the hint alone fits at large size
                    QVERIFY2(ed->shownStatus().startsWith(ed->statusLine().section(QLatin1Char('\n'), 0, 0)), qPrintable(where));
                    if (QLatin1String(textSize) == QLatin1String("normal") || (QLatin1String(textSize) == QLatin1String("large") && !c.call))
                        QVERIFY2(ed->shownStatus() == ed->statusLine(), qPrintable(where + QStringLiteral(": it all fits here")));
                    const QRect window(QPoint(0, 0), size);
                    QVERIFY2(window.contains(ed->cardRect()), qPrintable(where));
                    QVERIFY2(ed->cardRect().contains(ed->statusRect()) && ed->cardRect().contains(ed->saveRect()), qPrintable(where));
                    QVERIFY2(ed->statusRect().bottom() < ed->saveRect().top(), qPrintable(where + QStringLiteral(": the status is above the buttons")));
                    QVERIFY2(ed->bodyEdit()->geometry().bottom() < ed->statusRect().top() && ed->bodyEdit()->height() > 0, qPrintable(where + QStringLiteral(": the body is above the status")));
                    const theme::Metrics m = theme.metrics(size);
                    const text::LaidText laid = text::layoutText(ed->shownStatus(), text::uiStyle(static_cast<int>(m.textPx(32))), ed->statusRect().width());   // the dialog's note size
                    QVERIFY2(ed->statusRect().height() >= laid.height(), qPrintable(where + QStringLiteral(": what is shown of the error is in its box")));
                    QVERIFY2(ed->bodyEdit()->height() >= static_cast<int>(m.px(100)), qPrintable(where + QStringLiteral(": the body keeps its floor")));
                    delete ed;
                }
            }
        }
    }
    /// UX-D1: the contact the owner wrote in the settings is the one the editor holds to say whom to call (the overlay reads it as it opens the editor; the line itself is
    /// pinned in aRefusedSaveSaysWhatToDo...). A text with a lone surrogate is refused with the editor's own words, not the catalogue's, which speak of a file the editor
    /// does not have (reviewer): what to do at the spot, no support lines.
    void theEditorOpenedByTheLibraryHoldsTheContactWrittenInTheSettingsAndWordsItsOwnRefusals() {
        startWall();
        const QString contact = QStringLiteral("أبو أحمد 055 123 4567");
        QVERIFY(f.rt->config().update([&](config::Config& c) { c.supportContact = contact; }).ok());
        openLib();
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        ed->titleEdit()->setText(QString(QChar(0xD800)) + QLatin1Char('x'));
        ed->bodyEdit()->setPlainText(QStringLiteral("نص"));
        QVERIFY(!ed->submit());
        QCOMPARE(ed->supportContact(), contact);
        QCOMPARE(ed->statusLine(), library::strings::editorBadCharTitle() + QLatin1Char('\n') + library::strings::editorBadCharHint());
        QVERIFY2(!ed->statusLine().contains(errors::describe(std::string(content::kErrItemInvalid)).title), qPrintable(ed->statusLine()));
        QVERIFY2(!ed->statusLine().contains(shell::strings::supportCodeLabel()), qPrintable(ed->statusLine()));
    }
    void customItemOpensLikeAnyDeck() {
        startWall();
        auto r = svc().addCustom(0, QStringLiteral("دعائي"), QString(), QStringLiteral("سطر أول\nسطر ثان"));
        QVERIFY(r.ok());
        const auto rows = svc().rows(0, QString());
        QCOMPARE(rows.first().customTab, 0);
        QVERIFY(svc().open(rows.first()).ok());
        QVERIFY(st().slideshow().active());
        QCOMPARE(st().slideshow().snapshot().deck.kind, content::DeckKind::Custom);
    }

    // --- today's dua ---------------------------------------------------------------------------------------------------------------------------
    void todaysDuaCardFollowsTheEventOfTheDay() {
        startWall();
        auto cal = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
        QVERIFY(cal.ok());
        const auto civil = cal.value().fromHijri({1447, 1, 10});   // 10 Muharram: Ashura
        QVERIFY(civil.ok());
        common::CivilDateTime dt;
        dt.date = civil.value();
        dt.hour = 9;   // 12:00 local at +3
        f.clock.setUtc(common::utcMsFromUtcFields(dt));
        // off by default (config feature flag)
        QVERIFY(!svc().todaysDua());
        QVERIFY(f.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        const auto card = svc().todaysDua();
        QVERIFY(card);
        QCOMPARE(card->entry.id, QStringLiteral("ashura"));
        openLib();
        QVERIFY(lib()->todayRow());
        QCOMPARE(lib()->todayRow()->entry.id, QStringLiteral("ashura"));
        lib()->openToday();
        QVERIFY(st().slideshow().active());
        QCOMPARE(st().slideshow().snapshot().deck.id, QStringLiteral("ashura"));
    }
    void todaysDuaFallsBackToTheWeekdayAndIgnoresMissingDecks() {
        startWall({QStringLiteral("kumayl")});
        QVERIFY(f.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        // pure function: Thursday 2025-10-09 (Rabi al-thani 1447, no event, not Ramadan) -> kumayl; the pack above lacks it -> no card
        const auto card = svc().todaysDua();
        QVERIFY(!card);
        auto events = events::loadEvents(g_contentDir + QStringLiteral("/data/events.json"));
        auto rules = events::loadAutoContent(g_contentDir + QStringLiteral("/data/auto-content.json"));
        auto cal = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
        QVERIFY(events.ok() && rules.ok() && cal.ok());
        library::TodayInputs in;
        in.events = &events.value();
        in.rules = &rules.value();
        in.calendar = &cal.value();
        in.localDate = common::CivilDate{2025, 10, 9};
        in.now = common::UtcMs{1760000000000LL};
        const auto pick = library::pickTodaysDeck(in);
        QVERIFY(pick);
        QCOMPARE(QString::fromStdString(pick->id), QStringLiteral("kumayl"));
    }
    void todaysDuaPivotsAtMaghribButWeekdayStaysLocal() {
        startWall();
        auto events = events::loadEvents(g_contentDir + QStringLiteral("/data/events.json"));
        auto rules = events::loadAutoContent(g_contentDir + QStringLiteral("/data/auto-content.json"));
        auto cal = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
        QVERIFY(events.ok() && rules.ok() && cal.ok());
        const common::CivilDate ashura = cal.value().fromHijri({1447, 1, 10}).value();
        const common::CivilDate eve = common::addDays(ashura, -1);   // the evening before: the Islamic day is already 10 Muharram
        library::TodayInputs in;
        in.events = &events.value();
        in.rules = &rules.value();
        in.calendar = &cal.value();
        in.localDate = eve;
        common::CivilDateTime evening;
        evening.date = eve;
        evening.hour = 17;
        in.now = common::utcMsFromUtcFields(evening);
        common::CivilDateTime mg;
        mg.date = eve;
        mg.hour = 15;
        in.maghribToday = common::utcMsFromUtcFields(mg);
        QCOMPARE(QString::fromStdString(library::pickTodaysDeck(in)->id), QStringLiteral("ashura"));
        in.maghribToday = std::nullopt;   // no maghrib known: the plain date
        QVERIFY(QString::fromStdString(library::pickTodaysDeck(in)->id) != QStringLiteral("ashura"));
        in.maghribToday = common::utcMsFromUtcFields(mg);
        in.pivotEnabled = false;
        QVERIFY(QString::fromStdString(library::pickTodaysDeck(in)->id) != QStringLiteral("ashura"));
    }

    // --- search results, toggles and the stacking order --------------------------------------------------------------------------------------
    void openingAFromSearchResultLeavesNoLibraryOnTop() {
        startWall();
        openLib();
        f.key(Qt::Key_Slash);
        typeText(QStringLiteral("رقم"));
        lib()->flushSearch();
        QVERIFY(lib()->deckRowCount() > 0);
        f.key(Qt::Key_Return);
        QVERIFY(st().slideshow().active());
        QVERIFY(!lib());   // the library (level 94) would otherwise hide the slideshow (level 90)
        QVERIFY(f.ov().find(QString::fromLatin1(shell::ids::kSlideshow)));
    }
    void clickingASearchResultOpensItAndCloses() {
        startWall();
        openLib();
        lib()->searchEdit()->setText(QStringLiteral("رقم 4"));
        lib()->flushSearch();
        QCOMPARE(lib()->deckRowCount(), 1);
        QTest::mouseClick(lib(), Qt::LeftButton, Qt::NoModifier, lib()->rowRect(0).center());
        QVERIFY(st().slideshow().active());
        QVERIFY(!lib());
    }
    void theCloseControlIsTheWordNotACross() {   // ruling 111: one style on every screen
        startWall();
        openLib();
        const QRect r = lib()->closeRect();
        QVERIFY2(r.width() > r.height(), "a button wide enough for the word, not a square for a cross");
        QCOMPARE(library::strings::close(), QStringLiteral("إغلاق"));
    }
    void closeButtonAndToggleKeyCloseEvenWithTextInTheSearch() {
        startWall();
        openLib();
        lib()->searchEdit()->setText(QStringLiteral("دعاء"));
        lib()->flushSearch();
        QTest::mouseClick(lib(), Qt::LeftButton, Qt::NoModifier, lib()->closeRect().center());
        QVERIFY(!lib());
        openLib();
        f.key(Qt::Key_Slash);
        typeText(QStringLiteral("دعاء"));
        f.key(Qt::Key_F4);   // only Esc clears the text first; the toggle key closes
        QVERIFY(!lib());
    }
    void openingTodaysCardClosesTheLibraryToo() {
        startWall();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        auto cal = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
        common::CivilDateTime dt;
        dt.date = cal.value().fromHijri({1447, 1, 10}).value();
        dt.hour = 9;
        f.clock.setUtc(common::utcMsFromUtcFields(dt));
        openLib();
        QVERIFY(lib()->todayRow());
        QTest::mouseClick(lib(), Qt::LeftButton, Qt::NoModifier, lib()->todayOpenRect().center());
        QVERIFY(st().slideshow().active());
        QVERIFY(!lib());
    }

    // --- the shipped content ---------------------------------------------------------------------------------------------------------------------
    void realPackAndDataFilesList_andEveryTodaysDuaReferenceResolves() {
        g_contentDir = contentDir.path();
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_LIBRARY_PACK), g_contentDir + QStringLiteral("/content.pack")));
        QDir().mkpath(g_contentDir + QStringLiteral("/data"));
        for (const char* n : {"display-order.json", "aliases.json", "events.json", "auto-content.json", "tasbih.json"})
            QVERIFY(QFile::copy(QStringLiteral(MITHNAH_SOURCE_ROOT "/content/data/") + QString::fromLatin1(n), g_contentDir + QStringLiteral("/data/") + QString::fromLatin1(n)));
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        svc().ensureLoaded();
        QVERIFY2(svc().loadProblems().isEmpty(), qPrintable(svc().loadProblems().join(QLatin1Char(','))));
        QVERIFY(svc().tasbih());
        int shown = 0;
        for (int t = 0; t < 3; ++t) shown += svc().rows(t, QString()).size();
        QCOMPARE(shown, svc().index().visibleCount() - 1);   // every visible deck but the Tasbih is on exactly one tab
        for (const content::LibraryEntry& e : svc().index().entries()) {
            if (!e.hidden) continue;
            for (int t = 0; t < 3; ++t)
                for (const library::Row& r : svc().rows(t, QString())) QVERIFY2(r.entry.id != e.id, "a hidden deck is listed");
        }
        const auto rules = events::loadAutoContent(g_contentDir + QStringLiteral("/data/auto-content.json"));
        QVERIFY(rules.ok());
        std::vector<events::DeckRef> refs;
        for (const auto& kv : rules.value().eventToDeck) refs.push_back(kv.second);
        for (const auto& kv : rules.value().weekdayFallback) refs.push_back(kv.second);
        refs.push_back(rules.value().ramadanDeck);
        QVERIFY(refs.size() >= 10);
        QStringList unresolved, hidden;
        for (const events::DeckRef& r : refs) {
            const auto kind = content::parseDeckKind(QString::fromStdString(r.kind));
            const QString id = QString::fromStdString(r.id);
            QString resolved = id;
            const content::LibraryEntry* e = kind ? svc().index().find(*kind, id) : nullptr;
            if (!e && kind) {
                resolved = svc().index().resolveAlias(id);
                e = svc().index().find(*kind, resolved);
            }
            const QString name = QString::fromStdString(r.kind) + QLatin1Char(':') + id;
            if (e) continue;
            const content::LibraryEntry* any = kind ? svc().index().findAny(*kind, resolved) : nullptr;
            (any && any->hidden ? hidden : unresolved) << name;
        }
        QVERIFY2(unresolved.isEmpty(), qPrintable(QStringLiteral("today's-dua references that name no deck at all: ") + unresolved.join(QLatin1Char(' '))));
        // Known content fact (content/review/incomplete.tsv, director verdict): al-hujja is a hidden stub, so on the birth of the Mahdi the card
        // shows nothing rather than opening an unfinished text. This line fails when the set changes, so a change is seen and decided.
        QCOMPARE(hidden, QStringList{QStringLiteral("ziyarah:al-hujja")});
    }

    /// Ruling 902: the operator's window shows every page whole, never cut: the longest page of every fifth shipped deck, at the largest text size, on a small laptop
    /// beside a 4:3 projector. (All 12640 pages were walked once, 2026-12-28: they fit. That takes three minutes, and ten times that under ASan.)
    void theLongestPagesFitTheOperatorsWindow() {
        g_contentDir = contentDir.path();
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_LIBRARY_PACK), g_contentDir + QStringLiteral("/content.pack")));
        f.useTwoScreens({1024, 0, 1024, 768}, {0, 0, 1024, 600});
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        QVERIFY(f.rt->config().update([](config::Config& c) { c.textSize = QStringLiteral("x-large"); }).ok());
        svc().ensureLoaded();
        int decks = 0;
        for (int tab = 0; tab < 3; ++tab)
            for (const library::Row& row : svc().rows(tab, QString())) {
                if (decks++ % 5 != 0) continue;
                QVERIFY(svc().open(row).ok());
                const auto length = [this](int i) { return st().slideshow().pageAt(i)->lines.join(QLatin1Char(' ')).size(); };
                int longest = 0;
                for (int i = 1; i < st().slideshow().pageCount(); ++i)
                    if (length(i) > length(longest)) longest = i;
                st().slideshowGoto(longest);
                QCoreApplication::processEvents();
                QCOMPARE(f.desk()->shown().text, st().slideshow().currentPage()->lines);
                if (decks == 1) {   // the first one, for a person to look at
                    f.savePicture(&f.win(), "wall-longest");
                    f.savePicture(f.desk(), "desk-longest");
                }
                QVERIFY2(f.desk()->textFit().fits, qPrintable(QStringLiteral("%1 page %2").arg(st().slideshow().snapshot().deck.id).arg(longest + 1)));
            }
        QVERIFY(decks > 50);
    }

    /// The second press of the double click that chose a dua falls on the operator's window under the library: it presses none of the buttons there.
    void theDoubleClickOnARowPressesNothingOnTheOperatorsWindow() {
        f.useTwoScreens();
        startWall();
        openLib();
        QCOMPARE(lib()->window(), static_cast<QWidget*>(f.desk()));
        lib()->searchEdit()->setText(QStringLiteral("رقم 4"));
        lib()->flushSearch();
        QWindow* w = f.desk()->windowHandle();
        const QPoint at = lib()->mapTo(f.desk(), lib()->rowRect(0).center());
        QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, at);
        QVERIFY(st().slideshow().active());
        QVERIFY(!lib());
        QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, at);
        QCoreApplication::processEvents();
        QVERIFY(!deckScreen()->chromeVisible());
        for (const char* id : {"next", "close"}) {
            const QPoint button = f.desk()->buttonRect(QString::fromLatin1(id)).center();
            QTest::mouseClick(w, Qt::LeftButton, Qt::NoModifier, button);
            QVERIFY(st().slideshow().active());
            QCOMPARE(st().slideshow().page(), 0);
        }
        QTest::qWait(shell::Overlay::kOpenedByPressHoldMs + 100);
        QTest::mouseClick(w, Qt::LeftButton, Qt::NoModifier, f.desk()->buttonRect(QStringLiteral("next")).center());
        QCOMPARE(st().slideshow().page(), 1);
    }

    /// «بدّل الشاشتين» is kept in ui-prefs.json and holds from the first moment of the next start; with one screen the file is not even read for it.
    void theSwappedScreensAreKeptForTheNextStart() {
        f.useTwoScreens();
        startWall();
        QCOMPARE(f.win().geometry(), QRect(1280, 0, 1024, 768));
        QVERIFY(!readFile(dataPath(QStringLiteral("ui-prefs.json"))).contains("screensSwapped"));
        QVERIFY(f.win().swapScreens().ok());
        const QByteArray kept = readFile(dataPath(QStringLiteral("ui-prefs.json")));
        QVERIFY(library::parsePrefs(kept).screensSwapped);
        const auto startAgain = [&] {
            f.rt.reset();
            f.start({{"library", &wire}, {"slideshow", &wireSlides}}, [&](const QString& dir) { writeFile(dir + QStringLiteral("/ui-prefs.json"), kept); });
        };
        startAgain();
        QCOMPARE(f.win().geometry(), QRect(0, 0, 1280, 720));
        QCOMPARE(f.desk()->geometry(), QRect(1280, 0, 1024, 768));
        QVERIFY(f.win().screensSwapped());
        svc().ensureLoaded();
        QVERIFY(f.win().swapScreens().ok());
        QVERIFY(!readFile(dataPath(QStringLiteral("ui-prefs.json"))).contains("screensSwapped"));   // the file is again as it always was
        f.screens.resize(1);
        startAgain();
        QCOMPARE(f.win().geometry(), QRect(0, 0, 1280, 720));
        QVERIFY(!f.desk());
        QVERIFY(!f.win().screensSwapped());
    }

    /// Ruling 901, left from 1.0.12: a second dua chosen by a double click while one is shown. The deck's screen was open already, so nothing opens: the library
    /// closes over it, and the second press fell on the dua and showed its buttons for six seconds.
    void aDoubleClickOnARowOverAShownDuaShowsNoButtons_data() {
        QTest::addColumn<bool>("shown");
        QTest::newRow("a dua is shown already") << true;
        QTest::newRow("the first dua (a guard)") << false;
    }
    void aDoubleClickOnARowOverAShownDuaShowsNoButtons() {
        QFETCH(bool, shown);
        startWall();
        svc().ensureLoaded();
        if (shown) QVERIFY(svc().open(svc().rows(0, QString()).first()).ok());
        openLib();
        lib()->searchEdit()->setText(QStringLiteral("رقم 4"));
        lib()->flushSearch();
        QWindow* w = f.win().windowHandle();
        const QPoint at = lib()->mapTo(&f.win(), lib()->rowRect(0).center());
        for (int press = 0; press < 2; ++press) {
            QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, at);
            QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, at);
            QVERIFY(!lib());
            QVERIFY(deckScreen());
        }
        QVERIFY(st().slideshow().snapshot().deck.title.contains(QStringLiteral("رقم 4")));
        QCOMPARE(st().slideshow().page(), 0);
        QVERIFY(!deckScreen()->chromeVisible());
        // and a click that is meant for the dua shows them, a second later
        QTest::qWait(shell::Overlay::kOpenedByPressHoldMs + 100);
        QTest::mouseClick(w, Qt::LeftButton, Qt::NoModifier, QPoint(600, 300));
        QVERIFY(deckScreen()->chromeVisible());
    }

    // --- robustness ----------------------------------------------------------------------------------------------------------------------------
    void missingPackShowsAnEmptyLibraryNotACrash() {
        g_contentDir = contentDir.path();   // nothing in it
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        g_wiring.service->ensureLoaded();
        QVERIFY(!svc().loadProblems().isEmpty());
        openLib();
        QCOMPARE(lib()->deckRowCount(), 0);
        lib()->grab();   // paints the "library unavailable" state
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Return);
        QVERIFY(lib());
    }
    void corruptPrefsFileIsReplacedAndTheLibraryStillWorks() {
        makeContent();
        f.start({{"library", &wire}, {"slideshow", &wireSlides}}, [](const QString& dir) { writeFile(dir + QStringLiteral("/ui-prefs.json"), QByteArray("{{{ not json")); });
        g_wiring.service->ensureLoaded();
        QCOMPARE(svc().prefs().favourites.size(), 0);
        QVERIFY(svc().toggleFavourite(svc().rows(0, QString()).first()).ok());
        QCOMPARE(library::parsePrefs(readFile(dataPath(QStringLiteral("ui-prefs.json")))).favourites.size(), 1);
    }
    void futurePrefsAreKeptUntouched() {
        makeContent();
        const QByteArray future("{\"schema\":7,\"favourites\":[\"dua:kumayl\"]}");
        f.start({{"library", &wire}, {"slideshow", &wireSlides}}, [&](const QString& dir) { writeFile(dir + QStringLiteral("/ui-prefs.json"), future); });
        g_wiring.service->ensureLoaded();
        const auto st1 = svc().toggleFavourite(svc().rows(0, QString()).first());
        QVERIFY(!st1.ok());
        QCOMPARE(readFile(dataPath(QStringLiteral("ui-prefs.json"))), future);
    }
    void pageCountsComeFromThePaginatorAndAreLazy() {
        startWall();
        openLib();
        lib()->flushPageCounts();
        const auto n = lib()->shownPageCount(*lib()->rowAt(0));
        QVERIFY(n);
        QVERIFY(*n > 0);
        QCOMPARE(*n, *svc().pageCount(*lib()->rowAt(0)));
        lib()->grab();   // painting never computes anything
    }

    // Phase 7 orders (wave 3, U2): the count cached for an own item stayed after the item was edited.
    void editedItemShowsItsNewPageCountNotTheCachedOne() {
        startWall();
        openLib();
        const auto added = svc().addCustom(0, QStringLiteral("دعائي"), QString(), QStringLiteral("اللهم صل على محمد وآل محمد"));
        QVERIFY(added.ok());
        QCOMPARE(lib()->shownTitles().first(), QStringLiteral("دعائي"));
        lib()->flushPageCounts();
        const auto before = lib()->shownPageCount(*lib()->rowAt(0));
        QVERIFY(before);
        QString body;
        for (int i = 0; i < 150; ++i) body += QStringLiteral("اللهم صل على محمد وآل محمد وعجل فرجهم الشريف واجعلنا من أنصارهم وأعوانهم\n");
        QVERIFY(svc().updateCustom(0, added.value().id, QStringLiteral("دعائي"), QString(), body).ok());
        lib()->flushPageCounts();
        const auto after = lib()->shownPageCount(*lib()->rowAt(0));
        QVERIFY(after);
        QCOMPARE(*after, *svc().pageCount(*lib()->rowAt(0)));
        QVERIFY2(*after > *before, "the long text must paginate to more pages than the short one");
    }

    // Decision 7: the page count is read as Arabic is spoken.
    void pageCountUsesArabicNumberGrammar() {
        const QList<QPair<int, QString>> cases = {
            {1, QStringLiteral("صفحة واحدة")}, {2, QStringLiteral("صفحتان")},     {3, QStringLiteral("٣ صفحات")},
            {10, QStringLiteral("١٠ صفحات")},  {11, QStringLiteral("١١ صفحة")},  {12, QStringLiteral("١٢ صفحة")},
            {99, QStringLiteral("٩٩ صفحة")},   {226, QStringLiteral("٢٢٦ صفحة")}};
        for (const auto& c : cases) QCOMPARE(library::strings::pages(c.first), c.second);
    }
    // Decision 7: own items have the words «تعديل» and «حذف», each big enough to press, and a click on each does what it says.
    void editAndDeleteAreWordsThatAreBigEnoughAndWork() {
        startWall();
        openLib();
        QVERIFY(svc().addCustom(0, QStringLiteral("دعائي"), QString(), QStringLiteral("نص")).ok());
        QCOMPARE(library::strings::editLabel(), QStringLiteral("تعديل"));
        QCOMPARE(library::strings::deleteLabel(), QStringLiteral("حذف"));
        const QRect edit = lib()->editRect(0), del = lib()->deleteRect(0);
        QVERIFY(edit.isValid() && del.isValid());
        QVERIFY(!edit.intersects(del));
        QVERIFY(edit.width() > edit.height() && del.width() > del.height());   // a word, not a square icon
        QVERIFY(edit.height() * 2 >= lib()->rowRect(0).height() && del.height() * 2 >= lib()->rowRect(0).height());
        QVERIFY(lib()->rowRect(0).contains(edit) && lib()->rowRect(0).contains(del));
        QTest::mouseClick(lib(), Qt::LeftButton, Qt::NoModifier, del.center());
        QVERIFY(f.ov().find(QStringLiteral("library.confirm")));
        f.key(Qt::Key_Escape);
        QTest::mouseClick(lib(), Qt::LeftButton, Qt::NoModifier, edit.center());
        QVERIFY(f.ov().find(QStringLiteral("library.editor")));
    }

    // --- slideshow integration (font scale prefs, crash-resume) --------------------------------------------------------------------------------
    void fontScaleIsRememberedAcrossRestarts() {
        startWall();
        QCOMPARE(g_slides.settings->fontScale(), 1.0);
        QVERIFY(svc().open(svc().rows(0, QStringLiteral("رقم 3")).first()).ok());
        f.key(Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(g_slides.settings->fontScale(), 1.15);
        QCOMPARE(library::parsePrefs(readFile(dataPath(QStringLiteral("ui-prefs.json")))).fontScale, 1.15);
        f.rt.reset();
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        g_wiring.service->ensureLoaded();
        QCOMPARE(g_slides.settings->fontScale(), 1.15);
    }
    void crashResumeReopensTheDeckOnItsPage() {
        startWall();
        QVERIFY(svc().open(svc().rows(0, QStringLiteral("رقم 3")).first()).ok());
        const int pages = st().slideshow().pageCount();
        QVERIFY(pages >= 2);
        st().slideshowNext();
        QCOMPARE(st().slideshow().page(), 1);
        QVERIFY(f.rt->session().flush().ok());
        f.rt.reset();                    // "crash": no clean close of the deck
        f.clock.advanceMs(60 * 1000);    // one minute later
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        useTime(WallTime::Trusted);
        // no manual ensureLoaded(): the real trigger is the window's first paint -> deferred load -> loaded() -> resume
        QTRY_VERIFY_WITH_TIMEOUT(svc().isLoaded(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 2000);
        QCOMPARE(st().slideshow().snapshot().deck.title, QStringLiteral("دعاء رقم 3"));
        QCOMPARE(st().slideshow().page(), 1);
        QVERIFY(f.ov().find(QString::fromLatin1(shell::ids::kSlideshow)));
    }
    // --- UX-B4 (ruling 819): a deck that came back by itself gives the wall back ---------------------------------------------------------------------
    /// No key and no click: the deck is there on its page, says so in one line, and after three minutes the wall is shown. The place stays in the file.
    void aResumedDeckWithNoKeyGivesTheWallBackAfterThreeMinutesAndKeepsItsPlace() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        QCOMPARE(st().slideshow().page(), 1);
        slideshow::ResumedDeck* r = g_slides.resumed;
        QVERIFY(r && r->pending());
        QVERIFY(deckScreen() && deckScreen()->resumedLineShown());
        f.clock.advanceMs(slideshow::kResumedGiveBackMs - 1);
        QVERIFY(!r->giveBackIfDue());
        QVERIFY(st().slideshow().active());
        f.clock.advanceMs(1);
        QVERIFY(r->giveBackIfDue());
        QVERIFY(!st().slideshow().active());
        QVERIFY2(!f.ov().find(QString::fromLatin1(shell::ids::kSlideshow)), "the wall shows");
        QVERIFY(!r->pending());
        // the place is as it was stored: the close did not clear it
        QVERIFY(f.rt->session().flush().ok());
        const session::ResumeDecision d = storedPlace();
        QVERIFY2(d.point.has_value(), qPrintable(QString::number(static_cast<int>(d.skip))));
        QCOMPARE(d.point->page, 1);
    }
    /// From the first key or the first click it is an ordinary open deck: nothing gives the wall back, however long it stays.
    void aKeyOrAClickOnAResumedDeckMakesItAnOrdinaryOne_data() {
        QTest::addColumn<bool>("click");
        QTest::newRow("key") << false;
        QTest::newRow("click") << true;
    }
    void aKeyOrAClickOnAResumedDeckMakesItAnOrdinaryOne() {
        QFETCH(bool, click);
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        slideshow::ResumedDeck* r = g_slides.resumed;
        QVERIFY(r && r->pending());
        f.clock.advanceMs(slideshow::kResumedGiveBackMs - 1000);
        if (click) QTest::mouseClick(deckScreen(), Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
        else f.key(Qt::Key_Left);
        QVERIFY(!r->pending());
        QVERIFY(!deckScreen()->resumedLineShown());   // the line goes with the first key
        f.clock.advanceMs(10 * slideshow::kResumedGiveBackMs);
        QVERIFY(!r->giveBackIfDue());
        QVERIFY(st().slideshow().active());
        QVERIFY(f.ov().find(QString::fromLatin1(shell::ids::kSlideshow)));
        st().slideshowClose();   // an ordinary close, as always, clears the place
        QVERIFY(f.rt->session().flush().ok());
        QVERIFY(!storedPlace().point.has_value());
    }
    /// The first click on a deck that came back ends its line and shows the buttons; neither it nor the second press of a double click turns
    /// the page through a button nobody saw, and the next click does.
    void theClickThatEndsTheLineDoesNotTurnThePage() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        QCOMPARE(st().slideshow().page(), 1);
        slideshow::SlideshowOverlay* s = deckScreen();
        QVERIFY(s && s->resumedLineShown());
        QTest::mouseMove(s, QPoint(200, 200));
        QTest::mouseMove(s, QPoint(210, 210));
        QVERIFY(!s->chromeVisible() && s->resumedLineShown());   // moving the mouse shows nothing and ends nothing
        const theme::Metrics m = f.rt->host().theme.metrics(s->size());
        const QPoint prev(s->width() - static_cast<int>(m.px(36 + 150)), s->height() - static_cast<int>(m.px(34 + 48)));
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, prev);
        QVERIFY(!s->resumedLineShown());
        QVERIFY(!s->closeButtonRect().isEmpty());
        QVERIFY(s->prevButtonRect().isEmpty() && s->nextButtonRect().isEmpty());
        QCOMPARE(st().slideshow().page(), 1);
        QTest::mouseDClick(s, Qt::LeftButton, Qt::NoModifier, prev);   // the second press of a double click, long after the event loop has turned
        QCOMPARE(st().slideshow().page(), 1);
        QTRY_VERIFY(s->prevButtonRect().contains(prev));
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, prev);
        QCOMPARE(st().slideshow().page(), 0);
    }
    /// Ruling 822: the overlay manager's note of a phone driving the open slideshow (OverlayManager::noteActivity, which PhoneRemote calls for exactly the
    /// slideshow commands: pinned end to end in test_int_remote) is somebody being there: the three minutes end and the deck stays. A change of state that is no
    /// command, a re-layout of the deck by the text size, changes nothing.
    void aPhoneCommandEndsTheThreeMinutesAndAReLayoutDoesNot() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        slideshow::ResumedDeck* r = g_slides.resumed;
        QVERIFY(r && r->pending());
        f.rt->host().theme.setTextSize(QStringLiteral("x-large"));
        st().repaginateSlideshow();
        f.rt->host().theme.setTextSize(QStringLiteral("normal"));
        st().repaginateSlideshow();
        QVERIFY2(r->pending(), "a re-layout is no command, whatever it does to the page numbers");
        f.clock.advanceMs(slideshow::kResumedGiveBackMs - 1000);
        f.ov().noteActivity();   // what PhoneRemote does for a slideshow command, «next» on the last page included
        QVERIFY(!r->pending());
        f.clock.advanceMs(10 * slideshow::kResumedGiveBackMs);
        QVERIFY(!r->giveBackIfDue());
        QVERIFY(st().slideshow().active());
    }
    /// The wall's own line is what the room must see first: with a time warning at the start the deck does not come back at all, and the place stays.
    void aResumedDeckNeverOpensWhenTheWallHasATimeWarningOrNoTimeSource_data() {
        QTest::addColumn<int>("kind");
        QTest::newRow("a warning") << static_cast<int>(WallTime::Warning);
        QTest::newRow("no time source") << static_cast<int>(WallTime::NoSource);
    }
    void aResumedDeckNeverOpensWhenTheWallHasATimeWarningOrNoTimeSource() {
        QFETCH(int, kind);
        restartWithADeckOpen(60 * 1000, static_cast<WallTime>(kind));
        QTRY_VERIFY_WITH_TIMEOUT(svc().isLoaded(), 5000);
        QTest::qWait(100);
        QVERIFY2(!st().slideshow().active(), "no deck over the wall's warning or its «no clock» line");
        QVERIFY(!g_slides.resumed->pending());
        QVERIFY(!f.ov().find(QString::fromLatin1(shell::ids::kSlideshow)));
        QVERIFY(f.rt->session().flush().ok());
        const session::ResumeDecision d = storedPlace();
        QVERIFY2(d.point.has_value(), "the place is kept in the file");
        QCOMPARE(d.point->page, 1);
    }
    /// The real timer drives the give-back, not a call of the test: a short wait, the fake clock moved past it, and the timer's own firing closes the deck.
    void theTimerGivesTheWallBackByItself() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        slideshow::ResumedDeck* r = g_slides.resumed;
        QVERIFY(r && r->pending());
        r->setGiveBackMs(100);
        f.clock.advanceMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(!st().slideshow().active(), 5000);
        QVERIFY(!r->pending());
    }
    /// The first key settles it from inside the filter; the filter is taken off a turn later and the deck can be resumed and settled again.
    void theFirstKeySettlesItAndALaterResumeStillWorks() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        slideshow::ResumedDeck* r = g_slides.resumed;
        QVERIFY(r && r->pending());
        f.key(Qt::Key_Left);
        QVERIFY(!r->pending());
        QCoreApplication::processEvents();   // the filter goes outside its own dispatch
        r->begin(r->deckId());
        QVERIFY(r->pending());
        f.key(Qt::Key_Right);
        QVERIFY(!r->pending());
        QVERIFY(st().slideshow().active());
    }
    /// The three minutes are a length of time on the monotonic clock (ruling 621): somebody setting Windows' clock forward or back neither shortens nor prolongs them.
    void theThreeMinutesAreCountedOnTheMonotonicClock() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        slideshow::ResumedDeck* r = g_slides.resumed;
        QVERIFY(r && r->pending());
        QCOMPARE(r->msLeft(), slideshow::kResumedGiveBackMs);
        f.clock.advanceMs(60 * 1000);
        QCOMPARE(r->msLeft(), slideshow::kResumedGiveBackMs - 60 * 1000);
        const common::UtcMs now = f.clock.nowUtc();
        f.clock.setUtc(common::plusMs(now, 3LL * 3600 * 1000));   // the PC's clock set three hours forward
        QCOMPARE(r->msLeft(), slideshow::kResumedGiveBackMs - 60 * 1000);
        QVERIFY(!r->giveBackIfDue());
        f.clock.setUtc(common::plusMs(now, -3LL * 3600 * 1000));  // and three hours back
        QCOMPARE(r->msLeft(), slideshow::kResumedGiveBackMs - 60 * 1000);
        QVERIFY(!r->giveBackIfDue());
        QVERIFY(st().slideshow().active());
        f.clock.advanceMs(slideshow::kResumedGiveBackMs - 60 * 1000);
        QVERIFY(r->giveBackIfDue());
        QVERIFY(!st().slideshow().active());
    }
    /// The line says what happened and what to press, in the glossary's words, with the minutes the wall really waits; it fits at every window and text size.
    void theLineOnAResumedDeckFitsAtEveryWindowAndTextSize() {
        restartWithADeckOpen(60 * 1000);
        QTRY_VERIFY_WITH_TIMEOUT(st().slideshow().active(), 5000);
        slideshow::SlideshowOverlay* ov = deckScreen();
        QVERIFY(ov && ov->resumedLineShown());
        const QString line = slideshow::strings::resumedLine();
        QVERIFY2(line.contains(text::arabicIndicNumber(slideshow::kResumedGiveBackMs / common::kMsPerMinute)), qPrintable(line));
        QVERIFY2(!line.contains(QRegularExpression(QStringLiteral("[A-Za-z0-9%]"))), qPrintable(line));
        QVERIFY2(line.endsWith(QLatin1Char('.')), qPrintable(line));
        for (const char* textSize : {"normal", "large", "x-large"})
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                f.rt->host().theme.setTextSize(QLatin1String(textSize));
                ov->resize(size);
                const QRect box = ov->resumedLineRect();
                const QString where = QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height());
                QVERIFY2(!box.isEmpty() && QRect(QPoint(0, 0), size).contains(box), qPrintable(where));
                const theme::Metrics m = f.rt->host().theme.metrics(size);
                text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(theme::type::kSmall)));
                const QRectF inner = QRectF(box).adjusted(m.px(24), m.px(2), -m.px(24), -m.px(2));
                const text::FitResult fr = text::fitToBox(line, st, inner.size(), 14, st.pixelSize, 2);
                QVERIFY2(fr.fits && fr.lines <= 2, qPrintable(where + QStringLiteral(": size ") + QString::number(fr.pixelSize)));
                QVERIFY2(fr.pixelSize >= static_cast<int>(m.textPx(20)), qPrintable(where + QStringLiteral(": the line is not tiny: ") + QString::number(fr.pixelSize)));
            }
        f.key(Qt::Key_Left);
        QVERIFY(!ov->resumedLineShown() && ov->resumedLineRect().isEmpty());
    }
    void staleSessionDoesNotResume() {
        startWall();
        QVERIFY(svc().open(svc().rows(0, QStringLiteral("رقم 3")).first()).ok());
        QVERIFY(f.rt->session().flush().ok());
        f.rt.reset();
        f.clock.advanceMs(31LL * 60 * 1000);
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        g_wiring.service->ensureLoaded();
        QVERIFY(!st().slideshow().active());
    }
    void closedDeckDoesNotResume() {
        startWall();
        QVERIFY(svc().open(svc().rows(0, QStringLiteral("رقم 3")).first()).ok());
        st().slideshowClose();
        QVERIFY(f.rt->session().flush().ok());
        f.rt.reset();
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        g_wiring.service->ensureLoaded();
        QVERIFY(!st().slideshow().active());
    }

    // --- strings -------------------------------------------------------------------------------------------------------------------------------
    void everyLibraryStringHasGlyphsInTheUiFont() {
        QVERIFY(fonts::loadUiFont().ok());
        const QStringList all = library::strings::all();
        QVERIFY(all.size() > 30);
        for (const QString& s : all) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            const text::GlyphStats gs = t.stats();
            QVERIFY2(gs.missing == 0, qPrintable(QStringLiteral("missing glyph in: ") + s));
            QVERIFY2(gs.families.size() == 1, qPrintable(QStringLiteral("font fallback in: ") + s));
        }
    }
};

QTEST_MAIN(TestLibraryUi)
#include "test_library_ui.moc"
