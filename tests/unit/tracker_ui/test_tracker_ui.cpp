// The tracker screen over a real AppRuntime on the offscreen platform (work order 4-3). Keys go through the window (the real router).
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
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
    /// A click where no button ever stands: it shows the buttons, or starts their six seconds again.
    void reveal() { QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, QPoint(5, 5)); }

private slots:
    void init() {
        f.rt.reset();
        f.screens.clear();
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
        reveal();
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
        reveal();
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
        reveal();
        click(ov()->presetRect(Prayer::Dhuhr));
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Left);
        QCOMPARE(snap().rakah, 3);
        reveal();
        click(ov()->presetRect(Prayer::Dhuhr));
        QCOMPARE(*snap().prayer, Prayer::Dhuhr);
        QCOMPARE(snap().rakah, 3);
        f.key(Qt::Key_End);   // the tasbih after the prayer is kept too
        reveal();
        click(ov()->presetRect(Prayer::Dhuhr));
        QCOMPARE(snap().phase, Phase::Tasbih);
        reveal();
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
        reveal();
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
        reveal();
        QVERIFY(!ov()->imamRosterEmpty());
        QComboBox* c = ov()->imamCombo();
        QVERIFY(c->isVisible());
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
            reveal();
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
        reveal();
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
    void theCounterOpensWithoutButtons_data() {   // ruling 901
        QTest::addColumn<QString>("by");
        QTest::newRow("F5") << QStringLiteral("f5");
        QTest::newRow("the menu") << QStringLiteral("menu");
        QTest::newRow("a phone") << QStringLiteral("phone");
    }
    void theCounterOpensWithoutButtons() {
        QFETCH(QString, by);
        startWall();
        if (by == QLatin1String("f5")) f.key(Qt::Key_F5);
        else if (by == QLatin1String("menu")) f.ov().open(QString::fromLatin1(shell::ids::kTracker));
        else st().trackerOpen();
        QVERIFY(ov());
        QVERIFY(!ov()->chromeVisible());
        QVERIFY(!ov()->imamCombo()->isVisible());
        QVERIFY(ov()->closeRect().isNull() && ov()->modeRect().isNull() && ov()->resetRect().isNull());
        QVERIFY(ov()->prevRect().isNull() && ov()->nextRect().isNull());
    }

    void movingTheMouseShowsNothing() {
        startWall();
        openTracker();
        QTest::mouseMove(ov(), QPoint(5, 5));
        QTest::mouseMove(ov(), QPoint(9, 9));
        QMouseEvent move(QEvent::MouseMove, QPointF(300, 300), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(ov(), &move);
        QVERIFY(!ov()->chromeVisible());
        QVERIFY(!ov()->imamCombo()->isVisible());
        QVERIFY(ov()->nextRect().isNull());
    }

    void theKeyboardDrivesTheCounterWithoutShowingButtons() {
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        for (int k : {Qt::Key_Left, Qt::Key_Space, Qt::Key_Right, Qt::Key_End, Qt::Key_Right}) {
            f.key(k);
            QVERIFY(!ov()->chromeVisible());
        }
        QCOMPARE(snap().rakah, 4);
        f.key(Qt::Key_Home);
        QVERIFY(ov()->resetArmed());
        QVERIFY(!ov()->chromeVisible());
        waitForTheSecondPress();
        f.key(Qt::Key_Home);
        QCOMPARE(snap().rakah, 1);
        QVERIFY(!ov()->chromeVisible());
        QVERIFY(!ov()->imamCombo()->isVisible());
    }

    /// The real timer, not a call of the test: six seconds after the last click, and every click starts them again.
    void aClickShowsTheButtonsForSixSeconds() {
        startWall();
        openTracker();
        QCOMPARE(ov()->chromeTimeoutMs(), 6000);
        reveal();
        QVERIFY(ov()->chromeVisible());
        QVERIFY(ov()->imamCombo()->isVisible());
        QVERIFY(!ov()->nextRect().isNull());
        QTest::qWait(3000);
        reveal();
        QTest::qWait(4000);   // seven seconds after the first click, four after the second
        QVERIFY(ov()->chromeVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!ov()->chromeVisible(), 4000);
        QVERIFY(!ov()->imamCombo()->isVisible());
        QVERIFY(ov()->nextRect().isNull());
    }

    void theFirstClickOnlyShowsAndTheSecondPresses() {
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        reveal();
        const QRect next = ov()->nextRect();
        ov()->chromeTimedOut();
        click(next);
        QVERIFY(ov()->chromeVisible());
        QCOMPARE(snap().rakah, 1);
        click(next);
        QCOMPARE(snap().rakah, 2);
    }

    /// The second press of a double click finds the buttons the first one has shown: it neither closes the counter nor chooses a prayer, which would lose the count.
    void aDoubleClickPressesNoButtonNobodySaw() {
        startWall();
        openTracker();
        QVERIFY(st().trackerSelectPrayer(Prayer::Maghrib).applied() || snap().prayer == Prayer::Maghrib);
        f.key(Qt::Key_Left);
        QCOMPARE(snap().rakah, 2);
        reveal();
        const QPoint isha = ov()->presetRect(Prayer::Isha).center(), close = ov()->closeRect().center();
        ov()->chromeTimedOut();
        const auto second = [this](const QPoint& at) {
            QMouseEvent e(QEvent::MouseButtonDblClick, QPointF(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(ov(), &e);
        };
        second(isha);
        QVERIFY(!ov()->chromeVisible());
        for (const QPoint& at : {isha, close}) {
            QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, at);
            second(at);
            QVERIFY(ov());
            QCOMPARE(snap().rakah, 2);
            QVERIFY(snap().prayer == Prayer::Maghrib);
            ov()->chromeTimedOut();
        }
        // where the imam list appears, the second press goes to the list and not to the screen
        QComboBox* list = ov()->imamCombo();
        QVERIFY(!list->isVisible());
        const QPoint at = list->geometry().center();
        QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, at);
        QCOMPARE(ov()->childAt(at), static_cast<QWidget*>(list));
        QMouseEvent onTheList(QEvent::MouseButtonDblClick, QPointF(list->rect().center()), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(list, &onTheList);
        QVERIFY(!list->view()->isVisible());
    }

    void theDoubleClickThatOpensTheCounterShowsNoButton() {
        startWall();
        f.doubleClickThatOpens(QPoint(600, 400), [this] { QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kTracker))); });
        QVERIFY(ov());
        QVERIFY(!ov()->chromeVisible());
        QTest::qWait(shell::Overlay::kOpenedByPressHoldMs + 100);
        QTest::mouseClick(f.win().windowHandle(), Qt::LeftButton, Qt::NoModifier, QPoint(600, 400));
        QVERIFY(ov()->chromeVisible());
    }

    /// Home shows no button, so its arming must end by itself, and a click that only brings the buttons ends it too.
    void whatHomeArmsDoesNotOutliveTheChromeTime() {
        startWall();
        st().trackerSetRakahs(4);
        openTracker();
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Home);
        QVERIFY(ov()->resetArmed());
        QTRY_VERIFY_WITH_TIMEOUT(!ov()->resetArmed(), ov()->chromeTimeoutMs() + 2000);
        f.key(Qt::Key_Home);   // the first press again, not the second
        QCOMPARE(snap().rakah, 2);
        QVERIFY(ov()->resetArmed());
        reveal();
        QVERIFY(!ov()->resetArmed());
        QCOMPARE(snap().rakah, 2);
    }
    void theCloseControlIsTheWordNotACross() {   // ruling 111: one style on every screen
        startWall();
        openTracker();
        reveal();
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
        reveal();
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
        reveal();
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
        reveal();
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

        // Home is the same button: it arms without showing anything, and a held one is one press
        f.sendKey(QEvent::KeyPress, Qt::Key_Home, false);
        QVERIFY(!ov()->chromeVisible());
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
            reveal();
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

    // --- the operator's window (ruling 902) -----------------------------------------------------------------------------------------
    void theOperatorsWindowHasTheCounterAndEveryButtonOfIt() {
        f.useTwoScreens();
        startWall();
        st().trackerOpen();
        st().trackerSelectPrayer(Prayer::Dhuhr);
        QCoreApplication::processEvents();
        QCOMPARE(ov()->window(), static_cast<QWidget*>(&f.win()));
        const auto says = [this] { return f.desk()->shown(); };
        QCOMPARE(says().title, tracker::strings::prayerTitle(snap()));
        QCOMPARE(says().headline, tracker::strings::ordinal(1));
        f.pressOnDesk(QStringLiteral("next"));
        QCOMPARE(snap().rakah, 2);
        QCOMPARE(says().headline, tracker::strings::ordinal(2));
        f.savePicture(f.desk(), "desk-counter");
        f.savePicture(&f.win(), "wall-counter");
        const QString dhuhr = QStringLiteral("prayer:%1").arg(static_cast<int>(Prayer::Dhuhr)), asr = QStringLiteral("prayer:%1").arg(static_cast<int>(Prayer::Asr));
        f.pressOnDesk(dhuhr);   // the one that is lit
        QCOMPARE(snap().rakah, 2);
        // «إعادة» takes two presses (ruling 897), the second not before a second has passed
        f.pressOnDesk(QStringLiteral("reset"));
        QCOMPARE(snap().rakah, 2);
        const auto label = [&](const QString& id) {
            for (const auto& row : says().rows)
                for (const auto& b : row)
                    if (b.id == id) return b.label;
            return QString();
        };
        QCOMPARE(label(QStringLiteral("reset")), tracker::strings::resetArmed());
        f.pressOnDesk(QStringLiteral("reset"));
        QCOMPARE(snap().rakah, 2);
        waitForTheSecondPress();
        f.pressOnDesk(QStringLiteral("reset"));
        QCOMPARE(snap().rakah, 1);
        QCOMPARE(label(QStringLiteral("reset")), tracker::strings::reset());
        f.pressOnDesk(asr);
        QCOMPARE(*snap().prayer, Prayer::Asr);
        f.pressOnDesk(QStringLiteral("mode"));
        QVERIFY(snap().displayOnly);
        QVERIFY(f.desk()->buttonRect(QStringLiteral("next")).isEmpty());
        f.pressOnDesk(QStringLiteral("mode"));
        QVERIFY(!snap().displayOnly);
        // the list of imams: the choice is saved, and the worshippers see no button for it
        QVERIFY(f.desk()->list()->isVisible());
        QCOMPARE(f.desk()->list()->count(), ov()->imamCombo()->count());
        emit f.desk()->list()->activated(2);
        QCoreApplication::processEvents();
        QCOMPARE(f.rt->config().config().imamName, QStringLiteral("الشيخ علي"));
        QCOMPARE(f.desk()->list()->currentIndex(), 2);
        QCOMPARE(ov()->imamCombo()->currentIndex(), 2);
        QVERIFY(!ov()->chromeVisible());
        f.pressOnDesk(QStringLiteral("close"));
        QVERIFY(!snap().open);
        QVERIFY(!f.desk()->list()->isVisible());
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
