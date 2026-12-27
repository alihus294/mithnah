// The tracker screen over a real AppRuntime on the offscreen platform (work order 4-3). Keys go through the window (the real router).
#include <QAbstractItemView>
#include <QComboBox>
#include <QFile>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "fonts/font_set.h"
#include "library/library_wiring.h"
#include "shell_fixture.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"
#include "tracker/strings_ar.h"
#include "tracker/tracker_overlay.h"
#include "tracker/tracker_wiring.h"

using namespace mithnah;
using tracker::Phase;
using tracker::Prayer;
using tracker::TrackerOverlay;
using testutil::ShellFixture;

namespace {
QString g_contentDir;
void wireLib(shell::FeatureHost& host) {
    library::ContentPaths p;
    p.dir = g_contentDir;
    library::wireLibrary(host, p);
}
void wireTrack(shell::FeatureHost& host) { tracker::wireTracker(host); }
}  // namespace

class TestTrackerUi : public QObject {
    Q_OBJECT
    ShellFixture f;
    QTemporaryDir contentDir;

    static void compareKeys(const shell::KeyMap* registered, const shell::KeyMap* live) {
        QVERIFY(registered && live);
        QVERIFY(!registered->isEmpty());
        QCOMPARE(registered->bindings().size(), live->bindings().size());
        for (int i = 0; i < live->bindings().size(); ++i) {
            QCOMPARE(registered->bindings()[i].key, live->bindings()[i].key);
            QCOMPARE(int(registered->bindings()[i].modifiers), int(live->bindings()[i].modifiers));
            QCOMPARE(registered->bindings()[i].action, live->bindings()[i].action);
            QCOMPARE(registered->bindings()[i].descriptionAr, live->bindings()[i].descriptionAr);
            QVERIFY(!live->bindings()[i].descriptionAr.isEmpty());
        }
    }

    void startWall(bool withTasbihData = true) {
        g_contentDir = contentDir.path();
        if (withTasbihData) {
            QDir().mkpath(g_contentDir + QStringLiteral("/data"));
            QVERIFY(QFile::copy(QStringLiteral(MITHNAH_SOURCE_ROOT "/content/data/tasbih.json"), g_contentDir + QStringLiteral("/data/tasbih.json")));
        }
        f.start({{"library", &wireLib}, {"tracker", &wireTrack}});
        if (QTest::currentTestFailed()) return;
        f.rt->config().update([](config::Config& c) {
            c.imamList = QStringList{QStringLiteral("الشيخ أحمد"), QStringLiteral("الشيخ علي")};
        });
    }
    appstate::AppState& st() { return f.rt->state(); }
    const tracker::TrackerSnapshot& snap() { return st().tracker().snapshot(); }
    TrackerOverlay* ov() { return qobject_cast<TrackerOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kTracker))); }
    void openTracker() {
        f.key(Qt::Key_F5);
        QVERIFY(ov());
    }
    void click(const QRect& r) { QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, r.center()); }
    /// The second press of «إعادة» does not count before a second has passed.
    static void waitForTheSecondPress() { QTest::qWait(tracker::kResetGuardMs + 50); }
    void resetByHome() {
        f.key(Qt::Key_Home);
        waitForTheSecondPress();
        f.key(Qt::Key_Home);
    }
    void wake() {
        QTest::mouseMove(ov(), QPoint(5, 5));
        QTest::mouseMove(ov(), QPoint(9, 9));
    }

private slots:
    // The screen registers its keys with FeatureHost::addHelpSource; the registered table is the table of the live screen.
    void helpSourceIsRegisteredAndMatchesTheLiveKeys() {
        startWall();
        const std::vector<shell::FeatureHost::HelpKeySource>& sources = f.rt->host().helpSources();
        const auto it = std::find_if(sources.begin(), sources.end(), [](const auto& s) { return s.overlayId == QLatin1String(shell::ids::kTracker); });
        QVERIFY(it != sources.end());
        QCOMPARE(it->title, tracker::strings::helpTitle());
        const shell::KeyMap* registered = it->map();
        openTracker();
        compareKeys(registered, ov()->keyMap());
    }

    void init() {
        f.rt.reset();
        f.clock.setUtc(common::UtcMs{1760000000000LL});   // Thursday
        QDir(f.dir.path()).removeRecursively();
        QDir().mkpath(f.dir.path());
        QDir(contentDir.path()).removeRecursively();
        QDir().mkpath(contentDir.path());
    }

    // --- open / close ---------------------------------------------------------------------------------------------------------------------
    void f5OpensAndClosesTheTrackerAndTheState() {
        startWall();
        QVERIFY(!snap().open);
        openTracker();
        QVERIFY(snap().open);
        QCOMPARE(ov()->screen(), TrackerOverlay::Screen::Rakah);
        f.key(Qt::Key_F5);
        QVERIFY(!ov());
        QVERIFY(!snap().open);
    }
    void phoneOpensAndClosesTheScreen() {
        startWall();
        st().trackerOpen();
        QVERIFY(ov());
        st().trackerClose();
        QVERIFY(!ov());
    }
    void escClosesTheTrackerThroughTheState() {
        startWall();
        openTracker();
        f.key(Qt::Key_Escape);
        QVERIFY(!ov());
        QVERIFY(!snap().open);
    }

    // --- keys (right-to-left) ---------------------------------------------------------------------------------------------------------------
    void leftNextRightPrevious() {
        startWall();
        QVERIFY(st().trackerSetRakahs(4).accepted());
        openTracker();
        QCOMPARE(snap().rakah, 1);
        f.key(Qt::Key_Left);
        QCOMPARE(snap().rakah, 2);
        f.key(Qt::Key_Space);
        QCOMPARE(snap().rakah, 3);
        f.key(Qt::Key_PageDown);
        QCOMPARE(snap().rakah, 4);
        f.key(Qt::Key_Right);
        QCOMPARE(snap().rakah, 3);
        f.key(Qt::Key_PageUp);
        QCOMPARE(snap().rakah, 2);
        resetByHome();
        QCOMPARE(snap().rakah, 1);
        f.key(Qt::Key_Right);   // at the first rakah: nothing
        QCOMPARE(snap().rakah, 1);
    }
    void endGoesToTheTasbihAndLeftFromTheLastRakahToo() {
        startWall();
        st().trackerSetRakahs(2);
        openTracker();
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Left);   // after the last rakah: the tasbih
        QCOMPARE(snap().phase, Phase::Tasbih);
        QCOMPARE(ov()->screen(), TrackerOverlay::Screen::Tasbih);
        f.key(Qt::Key_Right);
        QCOMPARE(snap().phase, Phase::Rakah);
        QCOMPARE(snap().rakah, 2);
        resetByHome();
        f.key(Qt::Key_End);
        QCOMPARE(snap().phase, Phase::Tasbih);
        resetByHome();
        QCOMPARE(snap().phase, Phase::Rakah);
        QCOMPARE(snap().rakah, 1);
    }
    void screenAlwaysSaysWhatTheStateSays() {
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        for (int i = 1; i <= 4; ++i) {
            QCOMPARE(ov()->headline(), tracker::strings::ordinal(i));
            QCOMPARE(ov()->progressText(), tracker::strings::progress(i, 4));
            QCOMPARE(ov()->dotsFilled(), i);
            f.key(Qt::Key_Left);
        }
        QCOMPARE(ov()->progressText(), QString());
        QCOMPARE(ov()->dotsFilled(), 4);
        // a phone command changes the screen too
        st().trackerReset();
        QCOMPARE(ov()->headline(), tracker::strings::ordinal(1));
        st().trackerSelectPrayer(Prayer::Maghrib);
        QCOMPARE(ov()->progressText(), tracker::strings::progress(1, 3));
    }

    // --- display only ---------------------------------------------------------------------------------------------------------------------------
    void displayOnlyShowsThePrayerAndKeysDoNothing() {
        startWall();
        openTracker();
        st().trackerSelectPrayer(Prayer::Asr);
        wake();
        click(ov()->modeRect());
        QVERIFY(snap().displayOnly);
        QCOMPARE(ov()->screen(), TrackerOverlay::Screen::DisplayOnly);
        QCOMPARE(ov()->headline(), QStringLiteral("صلاة العصر"));
        f.key(Qt::Key_Left);
        f.key(Qt::Key_End);
        f.key(Qt::Key_Space);
        QCOMPARE(snap().rakah, 1);
        QCOMPARE(snap().phase, Phase::Rakah);
        click(ov()->nextRect());   // the buttons are dead too
        QCOMPARE(snap().rakah, 1);
        click(ov()->modeRect());
        QVERIFY(!snap().displayOnly);
        f.key(Qt::Key_Left);
        QCOMPARE(snap().rakah, 2);
    }
    void openingClearsDisplayOnlyFromTheOldVisit() {
        startWall();
        openTracker();
        st().trackerSetDisplayOnly(true);
        f.key(Qt::Key_F5);
        openTracker();
        QVERIFY(!snap().displayOnly);
    }

    // --- presets --------------------------------------------------------------------------------------------------------------------------------
    void presetButtonsSelectThePrayer() {
        startWall();
        openTracker();
        wake();
        click(ov()->presetRect(Prayer::Fajr));
        QCOMPARE(snap().rakahs, 2);
        QCOMPARE(*snap().prayer, Prayer::Fajr);
        click(ov()->presetRect(Prayer::Maghrib));
        QCOMPARE(snap().rakahs, 3);
        click(ov()->presetRect(Prayer::Isha));
        QCOMPARE(snap().rakahs, 4);
        QCOMPARE(*snap().prayer, Prayer::Isha);
    }
    /// 1.0.6, A-M1: a click on the prayer that is chosen already changes nothing; before, it sent the count back to the first rakah in the middle of a prayer.
    void clickingTheChosenPrayerKeepsTheCount() {
        startWall();
        openTracker();
        wake();
        click(ov()->presetRect(Prayer::Dhuhr));
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Left);
        QCOMPARE(snap().rakah, 3);
        wake();
        click(ov()->presetRect(Prayer::Dhuhr));
        QCOMPARE(*snap().prayer, Prayer::Dhuhr);
        QCOMPARE(snap().rakah, 3);
        f.key(Qt::Key_End);   // the tasbih after the prayer is kept too
        wake();
        click(ov()->presetRect(Prayer::Dhuhr));
        QCOMPARE(snap().phase, Phase::Tasbih);
        wake();
        click(ov()->presetRect(Prayer::Asr));   // another prayer still starts from its first rakah
        QCOMPARE(*snap().prayer, Prayer::Asr);
        QCOMPARE(snap().phase, Phase::Rakah);
        QCOMPARE(snap().rakah, 1);
    }
    void fridayPrayerOnlyOnFridays() {
        startWall();
        openTracker();
        QVERIFY(!ov()->shownPresets().contains(Prayer::Jumuah));   // Thursday
        QCOMPARE(ov()->shownPresets().size(), 5);
        f.clock.advanceMs(86400LL * 1000);                          // Friday
        QVERIFY(ov()->shownPresets().contains(Prayer::Jumuah));
        QCOMPARE(ov()->shownPresets().size(), 6);
        wake();
        click(ov()->presetRect(Prayer::Jumuah));
        QCOMPARE(snap().rakahs, 2);
        QCOMPARE(*snap().prayer, Prayer::Jumuah);
        f.clock.advanceMs(86400LL * 1000);                          // Saturday, but the phone chose Jumuah: the button stays
        QVERIFY(ov()->shownPresets().contains(Prayer::Jumuah));
    }

    // --- imam -----------------------------------------------------------------------------------------------------------------------------------
    void imamPickIsSavedAndLeftStillSteps() {
        startWall();
        openTracker();
        QVERIFY(!ov()->imamRosterEmpty());
        QComboBox* c = ov()->imamCombo();
        QCOMPARE(c->count(), 3);   // placeholder + two names
        QCOMPARE(c->itemText(0), tracker::strings::imamPlaceholder());
        QCOMPARE(c->focusPolicy(), Qt::NoFocus);
        c->setCurrentIndex(2);
        emit c->activated(2);
        QCOMPARE(f.rt->config().config().imamName, QStringLiteral("الشيخ علي"));
        QVERIFY(!c->hasFocus());
        QCOMPARE(snap().rakah, 1);
        f.key(Qt::Key_Left);   // old defect 3: the select kept focus and swallowed the arrows
        QCOMPARE(snap().rakah, 2);
        f.key(Qt::Key_Space);
        QCOMPARE(snap().rakah, 3);
        // clearing the choice
        c->setCurrentIndex(0);
        emit c->activated(0);
        QCOMPARE(f.rt->config().config().imamName, QString());
    }
    void failedImamSaveRevertsAndShowsAnError() {
        startWall();
        openTracker();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.imamName = QStringLiteral("الشيخ أحمد"); }).ok());
        QCOMPARE(ov()->imamCombo()->currentIndex(), 1);
        ov()->chooseImam(QString(2000, QLatin1Char('x')));   // refused by the config rules
        QCOMPARE(f.rt->config().config().imamName, QStringLiteral("الشيخ أحمد"));
        QCOMPARE(ov()->imamCombo()->currentIndex(), 1);   // back to the saved choice
        QVERIFY(f.win().toasts()->isShowing());
    }
    void imamChangedElsewhereUpdatesTheScreen() {
        startWall();
        openTracker();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.imamName = QStringLiteral("الشيخ علي"); }).ok());
        QCOMPARE(ov()->imamCombo()->currentIndex(), 2);
    }
    /// The closed list is narrow and shrinks its name; the open one shows every name whole.
    void theOpenListIsAsWideAsItsLongestName() {
        startWall();
        const QString name = QStringLiteral("الشيخ عبدالله محمد الحسن");
        QVERIFY(f.rt->config().update([&name](config::Config& c) { c.imamList = QStringList{name}; }).ok());
        openTracker();
        for (const char* size : {"large", "x-large"}) {
            f.rt->host().theme.setTextSize(QString::fromLatin1(size));
            QComboBox* c = ov()->imamCombo();
            const double need = QFontMetricsF(c->view()->font()).horizontalAdvance(name);
            c->showPopup();
            QVERIFY2(c->view()->width() >= need, size);
            c->hidePopup();
        }
    }
    void emptyRosterShowsTheHintNotAList() {
        startWall();
        QVERIFY(f.rt->config().update([](config::Config& c) {
                    c.imamList.clear();
                    c.imamName.clear();
                }).ok());
        openTracker();
        QVERIFY(ov()->imamRosterEmpty());
        QVERIFY(!ov()->imamCombo()->isVisible());
        ov()->grab();
    }
    void savedImamMissingFromTheRosterIsStillShown() {
        startWall();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.imamName = QStringLiteral("إمام آخر"); }).ok());
        openTracker();
        QCOMPARE(ov()->imamCombo()->currentText(), QStringLiteral("إمام آخر"));
    }

    // --- chrome -------------------------------------------------------------------------------------------------------------------------------
    void chromeHidesAfterTenSecondsAndFirstTouchOnlyRevealsIt() {
        startWall();
        openTracker();
        QCOMPARE(ov()->chromeTimeoutMs(), 10000);
        QVERIFY(ov()->chromeVisible());
        QVERIFY(ov()->imamCombo()->isVisible());
        ov()->chromeTimedOut();
        QVERIFY(!ov()->chromeVisible());
        QVERIFY(!ov()->imamCombo()->isVisible());
        QVERIFY(ov()->nextRect().isNull());
        QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, QPoint(50, 600));   // reveals only
        QVERIFY(ov()->chromeVisible());
        QCOMPARE(snap().rakah, 1);
        // keys work with the chrome hidden
        ov()->chromeTimedOut();
        f.key(Qt::Key_Left);
        QCOMPARE(snap().rakah, 2);
    }
    void theCloseControlIsTheWordNotACross() {   // ruling 111: one style on every screen
        startWall();
        openTracker();
        const QRect r = ov()->closeRect();
        QVERIFY2(r.width() > r.height(), "a button wide enough for the word, not a square for a cross");
        QCOMPARE(tracker::strings::close(), QStringLiteral("إغلاق"));
        QVERIFY2(!r.intersects(ov()->modeRect()), "the mode button and the close button do not overlap");
        QVERIFY2(r.right() < ov()->width() / 4 && r.bottom() < ov()->height() / 4, "top left, as on the other screens");
        QVERIFY2(!ov()->imamCombo()->isVisible() || !r.intersects(ov()->imamCombo()->geometry()), "the imam list and the close button do not overlap");
        QVERIFY2(ov()->modeRect().right() > ov()->width() * 9 / 10, "the close button's old place in the bar is used");
        click(r);
        QVERIFY(!ov());
    }

    void theTrackerClosesAfterThreeHoursWithoutInputAndNotBefore() {   // ruling 146
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        click(ov()->nextRect());   // input at 0
        now = 2 * 60 * 60 * 1000 + 59 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY(ov());
        now = 3 * 60 * 60 * 1000 + 1000;
        f.ov().idleCheck();
        QVERIFY(!ov());
        QVERIFY(!snap().open);   // back on the wall, the state agrees
    }

    void buttonsAreCommands() {
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        click(ov()->nextRect());
        click(ov()->nextRect());
        QCOMPARE(snap().rakah, 3);
        click(ov()->prevRect());
        QCOMPARE(snap().rakah, 2);
        click(ov()->resetRect());
        waitForTheSecondPress();
        click(ov()->resetRect());
        QCOMPARE(snap().rakah, 1);
        click(ov()->closeRect());
        QVERIFY(!ov());
        QVERIFY(!snap().open);
    }

    /// Finding 22: in the middle of a prayer one press never sends the count back.
    void goingBackToTheFirstRakahTakesTwoPresses() {
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Left);
        click(ov()->resetRect());
        QVERIFY(ov()->resetArmed());
        QCOMPARE(snap().rakah, 3);
        click(ov()->resetRect());   // a double click
        QVERIFY(ov()->resetArmed());
        QCOMPARE(snap().rakah, 3);
        waitForTheSecondPress();
        click(ov()->resetRect());
        QVERIFY(!ov()->resetArmed());
        QCOMPARE(snap().rakah, 1);

        // any other press disarms it: a button, a key, the phone, the controls hiding
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Left);
        click(ov()->resetRect());
        click(ov()->prevRect());
        QVERIFY(!ov()->resetArmed());
        QCOMPARE(snap().rakah, 2);
        click(ov()->resetRect());
        f.key(Qt::Key_Left);
        QVERIFY(!ov()->resetArmed());
        QCOMPARE(snap().rakah, 3);
        click(ov()->resetRect());
        QVERIFY(st().trackerPrev().accepted());
        QVERIFY(!ov()->resetArmed());
        click(ov()->resetRect());
        ov()->chromeTimedOut();
        QVERIFY(!ov()->resetArmed());
        QCOMPARE(snap().rakah, 2);

        // Home is the same button: it shows itself armed, and a held one is one press
        f.sendKey(QEvent::KeyPress, Qt::Key_Home, false);
        QVERIFY(ov()->chromeVisible());
        QVERIFY(ov()->resetArmed());
        waitForTheSecondPress();
        f.repeatKey(Qt::Key_Home);
        f.sendKey(QEvent::KeyRelease, Qt::Key_Home, false);
        QCOMPARE(snap().rakah, 2);
        f.key(Qt::Key_Home);
        QCOMPARE(snap().rakah, 1);
    }

    /// Finding 22: «إعادة» is not beside «السابق», has room for its armed words at every text size, and nothing on the row overlaps.
    void theResetButtonStandsAwayAndHoldsItsArmedWords() {
        startWall();
        openTracker();
        for (const char* size : {"normal", "large", "x-large"}) {
            QVERIFY(f.rt->config().update([&](config::Config& c) { c.textSize = QLatin1String(size); }).ok());
            wake();
            const QRect next = ov()->nextRect(), prev = ov()->prevRect(), imam = ov()->imamCombo()->geometry(), reset = ov()->resetRect(), mode = ov()->modeRect();
            QVERIFY2(next.right() < prev.left() && prev.right() < imam.left() && imam.right() < reset.left() && reset.right() < mode.left(), size);
            const int px = static_cast<int>(f.rt->theme().metrics(ov()->size()).textPx(theme::type::kBody));
            const text::LaidText t = text::layoutText(tracker::strings::resetArmed(), text::uiStyle(px), 4000, 1);
            QVERIFY2(t.lineWidth(0) + 2 * t.lineInset(0) <= reset.width(), size);
        }
    }

    // --- tasbih -------------------------------------------------------------------------------------------------------------------------------------
    void tasbihShowsThirtyFourThirtyThreeThirtyThreeAndTheHadithFromTheData() {
        startWall();
        openTracker();
        f.key(Qt::Key_End);
        QCOMPARE(ov()->screen(), TrackerOverlay::Screen::Tasbih);
        const auto tiles = ov()->tasbihTiles();
        QCOMPARE(tiles.size(), 3);
        QCOMPARE(tiles[0].count, 34);
        QCOMPARE(tiles[1].count, 33);
        QCOMPARE(tiles[2].count, 33);
        // the wording comes from tasbih.json, not from the code
        const auto data = QJsonDocument::fromJson([] {
                              QFile fl(QStringLiteral(MITHNAH_SOURCE_ROOT "/content/data/tasbih.json"));
                              fl.open(QIODevice::ReadOnly);
                              return fl.readAll();
                          }()).object().value(QStringLiteral("tasbih")).toObject();
        QCOMPARE(ov()->headline(), data.value(QStringLiteral("title")).toString());
        QCOMPARE(tiles[0].phrase, data.value(QStringLiteral("phrases")).toArray().at(0).toObject().value(QStringLiteral("phrase")).toString());
        QCOMPARE(ov()->hadithText(), data.value(QStringLiteral("virtue")).toObject().value(QStringLiteral("text")).toString());
        QVERIFY(ov()->hadithSource().contains(data.value(QStringLiteral("virtue")).toObject().value(QStringLiteral("attribution")).toString()));
        ov()->grab();
    }
    void tasbihWithoutTheDataFileStillShowsTheCounts() {
        startWall(false);
        openTracker();
        f.key(Qt::Key_End);
        const auto tiles = ov()->tasbihTiles();
        QCOMPARE(tiles.size(), 3);
        QCOMPARE(tiles[0].count, 34);
        QCOMPARE(tiles[2].count, 33);
        QCOMPARE(ov()->hadithText(), QString());
        QCOMPARE(ov()->headline(), tracker::strings::tasbihTitleFallback());
        ov()->grab();
    }

    // --- strings -------------------------------------------------------------------------------------------------------------------------------------
    /// Row 74: the tracker's six names, written out here (never read from the shared table); Friday's prayer is «الجمعة».
    void thePrayerNamesAreTheseWords() {
        QCOMPARE(tracker::strings::prayerName(Prayer::Fajr), QStringLiteral("الفجر"));
        QCOMPARE(tracker::strings::prayerName(Prayer::Dhuhr), QStringLiteral("الظهر"));
        QCOMPARE(tracker::strings::prayerName(Prayer::Jumuah), QStringLiteral("الجمعة"));
        QCOMPARE(tracker::strings::prayerName(Prayer::Asr), QStringLiteral("العصر"));
        QCOMPARE(tracker::strings::prayerName(Prayer::Maghrib), QStringLiteral("المغرب"));
        QCOMPARE(tracker::strings::prayerName(Prayer::Isha), QStringLiteral("العشاء"));
        QCOMPARE(tracker::strings::presetLabel(Prayer::Jumuah), QStringLiteral("الجمعة · ركعتان"));
    }

    void everyTrackerStringHasGlyphsInTheUiFont() {
        QVERIFY(fonts::loadUiFont().ok());
        const QStringList all = tracker::strings::all();
        QVERIFY(all.size() > 30);
        for (const QString& s : all) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            const text::GlyphStats gs = t.stats();
            QVERIFY2(gs.missing == 0, qPrintable(QStringLiteral("missing glyph in: ") + s));
            QVERIFY2(gs.families.size() == 1, qPrintable(QStringLiteral("font fallback in: ") + s));
        }
    }

    /// Ruling 701: a held Space is one rakah; the arrow repeats (a guard). Before the change: it runs through all of them into the tasbih.
    void aHeldSpaceIsOneRakah() {
        startWall();
        QVERIFY(st().trackerSetRakahs(4).accepted());
        openTracker();
        f.hold(Qt::Key_Space);
        QCOMPARE(snap().rakah, 2);
        QCOMPARE(snap().phase, Phase::Rakah);
        f.hold(Qt::Key_Left, 1);
        QCOMPARE(snap().rakah, 4);
    }
};

QTEST_MAIN(TestTrackerUi)
#include "test_tracker_ui.moc"
