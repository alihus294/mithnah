// The operator's window (shell/desk_window.h, ruling 902): with two screens the worshippers' has the wall, a dua and the counter, and everything else is on the
// operator's; with one screen nothing is different. Lists of screens of our own on the offscreen platform; keys go through the real path of either window.
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalSpy>
#include <QThread>

#include <atomic>

#include "shell/desk_window.h"
#include "shell/floating_menu.h"
#include "shell/pin_pad.h"
#include "shell/projector.h"
#include "shell/quit_dialog.h"
#include "shell/strings_ar.h"
#include "shell_fixture.h"

using namespace mithnah;
using namespace mithnah::shell;
using testutil::ShellFixture;

namespace {

const screens::Screen kLaptop{"laptop", {0, 0, 1280, 720}, true};
const screens::Screen kProjector{"projector", {1280, 0, 1024, 768}, false};

/// A screen before the worshippers: counts the keys that reach it.
class Page : public Overlay {
public:
    Page(const char* id, int lvl, QWidget* parent) : Overlay(QString::fromLatin1(id), lvl, parent) {
        keys_.add({Qt::Key_PageDown}, QStringLiteral("next"), QStringLiteral("التالي"));
    }
    const KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString&) override {
        ++turned;
        return true;
    }
    int turned = 0;

private:
    KeyMap keys_;
};

/// A panel of the operator with a field and a «نعم».
class Panel : public Overlay {
public:
    Panel(const char* id, int lvl, QWidget* parent) : Overlay(QString::fromLatin1(id), lvl, parent), yes(new QPushButton(QStringLiteral("نعم"), this)), field(new QLineEdit(this)) {
        yes->setGeometry(10, 60, 100, 30);
        field->setGeometry(10, 10, 300, 30);
    }
    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    QPushButton* yes;
    QLineEdit* field;
};

void registerScreens(FeatureHost& host) {
    host.overlays().registerFactory(QString::fromLatin1(ids::kSettings), [](QWidget* parent) -> Overlay* { return new Panel(ids::kSettings, level::kSettings, parent); });
    host.overlays().registerFactory(QString::fromLatin1(ids::kLibrary), [](QWidget* parent) -> Overlay* { return new Panel(ids::kLibrary, level::kLibrary, parent); });
    host.overlays().registerFactory(QString::fromLatin1(ids::kSlideshow), [](QWidget* parent) -> Overlay* { return new Page(ids::kSlideshow, level::kSlideshow, parent); });
    host.overlays().registerFactory(QString::fromLatin1(ids::kTracker), [](QWidget* parent) -> Overlay* { return new Page(ids::kTracker, level::kTracker, parent); });
}

}  // namespace

class TestAppDesk : public QObject {
    Q_OBJECT
    std::unique_ptr<ShellFixture> f_;

    ShellFixture& f() { return *f_; }
    void startWith(std::vector<screens::Screen> screens) {
        f_ = std::make_unique<ShellFixture>();
        f().screens = std::move(screens);
        f().start({{"test", &registerScreens}});
    }
    DeskWindow* desk() { return f().win().desk(); }
    Overlay* open(const char* id) { return f().ov().open(QString::fromLatin1(id)); }
    Overlay* find(const char* id) { return f().ov().find(QString::fromLatin1(id)); }
    /// Not qWaitForWindowActive() nor isActiveWindow(): Qt calls a window active when the one that owns it is.
    static void activate(QWidget* window) {
        window->activateWindow();
        QTRY_COMPARE(QApplication::activeWindow(), window);
    }
    static void keyTo(QWidget* window, int key) {
        activate(window);
        QTest::keyClick(window->windowHandle(), static_cast<Qt::Key>(key));
    }

    /// Windows says something else of the screens, and it stands still.
    void screensBecome(std::vector<screens::Screen> screens) {
        f().screens = std::move(screens);
        QSignalSpy changed(&f().win(), &MainWindow::screensChanged);
        f().win().screensNoted();
        QCOMPARE(changed.count(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(changed.count(), 1, 5000);
        QCoreApplication::processEvents();
    }

    // the one button of the projector
    struct FakeWindows {
        int connected = 2, extended = 0, chooser = 0;
        std::optional<QPoint> laptop = QPoint(0, 0);
        std::function<bool()> extend = [] { return true; };
    };
    ProjectorSetup* projector(FakeWindows* w) {
        ProjectorBackend b;
        b.connected = [w] { return w->connected; };
        b.extend = [w] { ++w->extended; return w->extend(); };
        b.laptop = [w] { return w->laptop; };
        b.openChooser = [w] { ++w->chooser; return true; };
        auto* p = new ProjectorSetup(&f().win(), b, nullptr, &f().win());
        f().win().menu()->setFirst([p] { return p->label(); }, [p] { p->press(); });
        return p;
    }
    QString said() { return f().win().toasts()->current() ? f().win().toasts()->current()->title : QString(); }
    MenuPanel* menu() { return static_cast<MenuPanel*>(open(ids::kMenu)); }

private slots:
    void cleanup() { f_.reset(); }

    void oneScreenHasOneWindow_data() {
        QTest::addColumn<int>("screens");
        QTest::newRow("no list, as every other test") << 0;
        QTest::newRow("one screen") << 1;
        QTest::newRow("two that show the same") << 2;
    }
    void oneScreenHasOneWindow() {
        QFETCH(int, screens);
        const screens::Screen copy{"projector", kLaptop.geometry, false};
        startWith(screens == 0 ? std::vector<screens::Screen>{} : screens == 1 ? std::vector<screens::Screen>{kLaptop} : std::vector<screens::Screen>{kLaptop, copy});
        QVERIFY(!desk());
        QVERIFY(!f().win().findChild<DeskWindow*>());
        QCOMPARE(f().win().size(), QSize(1280, 720));
        for (const char* id : {ids::kSlideshow, ids::kSettings}) QCOMPARE(open(id)->parentWidget(), &f().win());
        QCOMPARE(f().ov().top(), find(ids::kSettings));
        QCOMPARE(f().win().menu()->parentWidget(), &f().win());
        QCOMPARE(f().win().toasts()->parentWidget(), &f().win());
    }

    void withTwoScreensTheWorshippersSeeOnlyTheWallADuaAndTheCounter() {
        startWith({kLaptop, kProjector});
        QVERIFY(desk());
        QVERIFY(desk()->isVisible());
        QCOMPARE(f().win().geometry(), QRect(1280, 0, 1024, 768));
        QCOMPARE(desk()->geometry(), QRect(0, 0, 1280, 720));
        for (const char* id : {ids::kSlideshow, ids::kTracker}) {
            Overlay* o = open(id);
            QCOMPARE(o->window(), &f().win());
            QCOMPARE(o->geometry(), f().win().rect());
        }
        for (const char* id : {ids::kSettings, ids::kLibrary, ids::kMenu, ids::kQuit}) {
            Overlay* o = open(id);
            QVERIFY2(o, id);
            QCOMPARE(o->window(), desk());
            QCOMPARE(o->geometry(), desk()->rect());
            QVERIFY(o->isVisible());
        }
        f().win().toasts()->post({QStringLiteral("t"), ToastSpec::Kind::Info, QStringLiteral("حُفظ"), {}, {}, 0, {}, {}});
        QCOMPARE(f().win().toasts()->window(), desk());
        QCOMPARE(f().win().menu()->window(), desk());
        QCOMPARE(f().win().wall()->window(), &f().win());
        // nothing else stands on the worshippers' screen
        for (QWidget* w : f().win().findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
            if (w->isVisible() && !w->isWindow()) QVERIFY(w == f().win().wall() || w == find(ids::kSlideshow) || w == find(ids::kTracker));
    }

    void f3WithoutAClickWorksOnEitherWindow() {   // ruling 892
        startWith({kLaptop, kProjector});
        keyTo(&f().win(), Qt::Key_F3);
        QVERIFY(find(ids::kSettings));
        QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(desk()));   // where the keyboard is needed next
        keyTo(desk(), Qt::Key_F3);
        QVERIFY(!find(ids::kSettings));
        keyTo(desk(), Qt::Key_F3);
        QVERIFY(find(ids::kSettings));
        keyTo(&f().win(), Qt::Key_Escape);
        QVERIFY(!find(ids::kSettings));
    }

    void aPanelOfTheOperatorOwnsTheKeyboardWhateverStandsBeforeTheWorshippers() {
        startWith({kLaptop, kProjector});
        auto* settings = static_cast<Panel*>(open(ids::kSettings));
        auto* counter = static_cast<Page*>(open(ids::kTracker));   // a phone opens it: its level is above the settings'
        QCOMPARE(f().ov().top(), settings);
        QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(desk()));
        settings->field->setFocus();
        for (const int k : {Qt::Key_1, Qt::Key_2}) QTest::keyClick(desk()->windowHandle(), static_cast<Qt::Key>(k));
        QCOMPARE(settings->field->text(), QStringLiteral("12"));
        QTest::keyClick(desk()->windowHandle(), Qt::Key_Escape);
        QVERIFY(!find(ids::kSettings));
        QVERIFY(find(ids::kTracker));
        keyTo(desk(), Qt::Key_PageDown);   // and the presenter turns the page from the operator's window
        QCOMPARE(counter->turned, 1);
        keyTo(&f().win(), Qt::Key_PageDown);
        QCOMPARE(counter->turned, 2);
    }

    void theMenuOpensOverADuaAndLeavesThePresenterItsKeys() {
        startWith({kLaptop, kProjector});
        auto* dua = static_cast<Page*>(open(ids::kSlideshow));
        keyTo(desk(), Qt::Key_F2);
        QVERIFY(find(ids::kMenu));
        QCOMPARE(f().ov().top(), find(ids::kMenu));
        keyTo(desk(), Qt::Key_PageDown);
        QCOMPARE(dua->turned, 1);
        keyTo(desk(), Qt::Key_Escape);
        QVERIFY(!find(ids::kMenu));
        QVERIFY(find(ids::kSlideshow));
        QTest::mouseClick(f().win().menu(), Qt::LeftButton);
        QVERIFY(find(ids::kMenu));
    }

    void onOneScreenTheMenuStillDoesNotOpenOverADua() {
        startWith({kLaptop});
        open(ids::kSlideshow);
        f().key(Qt::Key_F2);
        QVERIFY(!find(ids::kMenu));
    }

    void anOpenedPanelPutsTheFocusOnItselfAndNotOnYes() {   // ruling 151
        startWith({kLaptop, kProjector});
        keyTo(&f().win(), Qt::Key_F3);
        auto* settings = static_cast<Panel*>(find(ids::kSettings));
        QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(desk()));
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(settings));
        QVERIFY(!settings->yes->hasFocus());
    }

    void closingTheOperatorsWindowAsksToQuit() {
        startWith({kLaptop, kProjector});
        QVERIFY(!desk()->close());
        QVERIFY(desk()->isVisible());
        QVERIFY(find(ids::kQuit));
        QCOMPARE(find(ids::kQuit)->window(), desk());
        QVERIFY(f().exits.empty());
    }

    void whoWatchesOneWindowHearsTheActivationOfBoth() {   // ruling 735: the time questions hold their buttons back then
        startWith({kLaptop, kProjector});
        struct Watcher : QObject {
            int heard = 0;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type() == QEvent::WindowActivate) ++heard;
                return false;
            }
        } onWall, onDesk;
        f().win().installEventFilter(&onWall);
        desk()->installEventFilter(&onDesk);
        activate(&f().win());
        for (QWidget* window : {static_cast<QWidget*>(desk()), static_cast<QWidget*>(&f().win())}) {
            onWall.heard = onDesk.heard = 0;
            activate(window);
            QVERIFY(onWall.heard >= 1);   // on this platform Qt tells the owner by itself as well
            QVERIFY(onDesk.heard >= 1);
        }
        QVERIFY2(desk()->findChild<OverlayManager*>() && f().win().findChild<OverlayManager*>(), "the cards look for the manager under the window they stand in");
    }

    // --- coming and going ------------------------------------------------------------------------------------------------------------
    /// What the operator was typing, where the cursor stood in it, the dua and a message: all of it survives the projector's coming, its other size and its going.
    void aProjectorComesChangesAndGoesAndNothingIsLost() {
        startWith({kLaptop});
        auto* dua = static_cast<Page*>(open(ids::kSlideshow));
        auto* settings = static_cast<Panel*>(open(ids::kSettings));
        activate(&f().win());
        settings->field->setFocus();
        settings->field->setText(QStringLiteral("12345"));
        settings->field->setCursorPosition(2);
        f().win().toasts()->post({QStringLiteral("t"), ToastSpec::Kind::Info, QStringLiteral("حُفظ"), {}, {}, 0, {}, {}});
        const auto nothingLost = [&](QWidget* operators) {
            QCOMPARE(find(ids::kSlideshow), dua);
            QCOMPARE(find(ids::kSettings), settings);
            QVERIFY(dua->isVisible() && settings->isVisible());
            QCOMPARE(dua->window(), &f().win());
            QCOMPARE(dua->geometry(), f().win().rect());
            QCOMPARE(settings->window(), operators);
            QCOMPARE(settings->geometry(), operators->rect());
            QCOMPARE(settings->field->text(), QStringLiteral("12345"));
            QCOMPARE(settings->field->cursorPosition(), 2);
            QCOMPARE(operators->focusWidget(), static_cast<QWidget*>(settings->field));
            QCOMPARE(f().win().toasts()->window(), operators);
            QVERIFY(f().win().toasts()->isVisible());
            QCOMPARE(f().win().menu()->window(), operators);
            QCOMPARE(f().win().wall()->geometry(), f().win().rect());
        };
        screensBecome({kLaptop, kProjector});
        QVERIFY(desk());
        nothingLost(desk());
        QCOMPARE(f().win().geometry(), QRect(1280, 0, 1024, 768));
        screensBecome({kLaptop, {"projector", {1280, 0, 1920, 1080}, false}});
        nothingLost(desk());
        QCOMPARE(f().win().geometry(), QRect(1280, 0, 1920, 1080));
        screensBecome({kLaptop});
        QVERIFY(!desk());
        QCOMPARE(f().win().geometry(), QRect(0, 0, 1280, 720));
        nothingLost(&f().win());
        QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(&f().win()));   // and the keyboard goes on where it was
        QTest::keyClick(f().win().windowHandle(), Qt::Key_9);
        QCOMPARE(settings->field->text(), QStringLiteral("129345"));
    }

    /// When this window has the worshippers' place, nothing of the operator's is on it any more.
    void aPanelLeavesTheWindowBeforeItGoesToTheWorshippers() {
        startWith({kLaptop});
        QWidget* settings = open(ids::kSettings);
        struct Watch : QObject {
            std::function<void()> look;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type() == QEvent::Move || e->type() == QEvent::Resize || e->type() == QEvent::Paint) look();
                return false;
            }
        } watch;
        int places = 0, left = 0;
        watch.look = [&] {
            if (f().win().x() != kProjector.geometry.x) return;
            ++places;
            for (QWidget* w : {settings, static_cast<QWidget*>(f().win().menu()), static_cast<QWidget*>(f().win().toasts())}) left += w->window() == &f().win();
        };
        f().win().installEventFilter(&watch);
        screensBecome({kLaptop, kProjector});
        f().win().removeEventFilter(&watch);
        QVERIFY(places > 0);
        QCOMPARE(left, 0);
        QCOMPARE(settings->window(), desk());
    }

    /// Full screen, as in a mosque: showing the worshippers' window anew takes the keyboard, and the operator who types gets it back.
    void theKeyboardStaysWithThePanelWhateverTheProjectorDoes() {
        startWith({kLaptop});
        f().win().showWall(true, QSize());
        auto* settings = static_cast<Panel*>(open(ids::kSettings));
        activate(&f().win());
        settings->field->setFocus();
        screensBecome({kLaptop, kProjector});
        QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(desk()));
        QVERIFY(settings->field->hasFocus());
        screensBecome({kLaptop, {"projector", {1280, 0, 1920, 1080}, false}});
        QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(desk()));
        QVERIFY(settings->field->hasFocus());
        QTest::keyClick(desk()->windowHandle(), Qt::Key_7);
        QCOMPARE(settings->field->text(), QStringLiteral("7"));
    }

    /// 1.0.13 left the taskbar that Windows makes for a new screen over the worshippers' screen: it is looked for after a second screen came, never with one screen.
    void theTaskbarOfANewScreenIsLookedForOnlyWhileThereAreTwo() {
        startWith({kLaptop});
        QVERIFY(!f().win().watchesNewBar());
        screensBecome({kLaptop, kProjector});
        QVERIFY(!f().win().watchesNewBar());   // not full screen: a window among others
        screensBecome({kLaptop});
        f().win().showWall(true, QSize());
        QVERIFY(!f().win().watchesNewBar());
        screensBecome({kLaptop, kProjector});
        QVERIFY(f().win().watchesNewBar());
        screensBecome({kLaptop});
        QVERIFY(!f().win().watchesNewBar());
    }

    void theTaskbarIsLookedForWhenTheProgramStartsWithTwoScreens() {
        f_ = std::make_unique<ShellFixture>();
        f().screens = {kLaptop, kProjector};
        f().fullScreen = true;
        f().start({{"test", &registerScreens}});
        QVERIFY(f().win().twoScreens());
        QVERIFY(f().win().watchesNewBar());
    }

    void onePressMakesTheProjectorAScreenOfItsOwnAndTheNextTurnsThemRound() {
        startWith({kLaptop});
        bool kept = true;   // from a time when the projector was the first screen of Windows; now that would put the wall on the laptop
        f().win().setScreenChoice({[&kept] { return kept; }, [&kept](bool s) { kept = s; return common::Status::success(); }});
        FakeWindows w;
        ProjectorSetup* p = projector(&w);
        MenuPanel* m = menu();
        QCOMPARE(m->entries().first().label, strings::projectorSetUp());
        QCOMPARE(m->selected(), 1);   // Enter does not fall on it
        QCOMPARE(m->entries()[1].overlayId, QString::fromLatin1(ids::kSettings));
        m->activate(0);
        QVERIFY(!find(ids::kMenu));
        QVERIFY(p->working());
        QCOMPARE(said(), strings::projectorWorking());
        p->press();   // a second press while Windows works
        QTRY_COMPARE(w.extended, 1);
        f().screens = {kLaptop, kProjector};   // Windows did it
        f().win().screensNoted();
        QTRY_VERIFY_WITH_TIMEOUT(!p->working(), 5000);
        QVERIFY(desk());
        QCOMPARE(f().win().geometry(), QRect(1280, 0, 1024, 768));   // the laptop is the operator's, whatever was kept
        QVERIFY(!kept);
        QCOMPARE(said(), strings::projectorDone());
        QCOMPARE(f().win().toasts()->window(), desk());
        m = menu();
        QCOMPARE(m->entries().first().label, strings::projectorSwap());
        QTest::qWait(ProjectorSetup::kPressHoldMs);
        m->activate(0);
        p->press();   // the second press of a double click
        QCOMPARE(f().win().geometry(), QRect(0, 0, 1280, 720));
        QVERIFY(kept);
        QCOMPARE(said(), strings::projectorSwapped());
        QCOMPARE(w.extended, 1);   // Windows is not touched while it shows two screens
    }

    void withTwoOutsideScreensTheMessageNamesTheWayToTurnThemRound() {
        startWith({kLaptop});
        FakeWindows w;
        w.laptop.reset();
        ProjectorSetup* p = projector(&w);
        p->press();
        screensBecome({kLaptop, kProjector});
        QVERIFY(!p->working());
        QCOMPARE(said(), strings::projectorDoneLook());
        QCOMPARE(f().win().geometry(), QRect(1280, 0, 1024, 768));
    }

    /// Windows that needs longer than the button waits: nothing is given up and nothing asked twice while it works.
    void aSlowWindowsIsWaitedFor() {
        startWith({kLaptop});
        FakeWindows w;
        std::atomic<bool> go{false};
        w.extend = [&go] {
            while (!go) QThread::msleep(20);
            return false;
        };
        ProjectorSetup* p = projector(&w);
        p->press();
        QTest::qWait(ProjectorSetup::kGiveUpMs + 500);
        const bool waited = p->working() && w.chooser == 0;
        w.connected = 1;   // and the cable was pulled out in the end
        go = true;
        QVERIFY(waited);
        QTRY_VERIFY(!p->working());
        QCOMPARE(w.extended, 1);
        QCOMPARE(w.chooser, 0);
        QCOMPARE(said(), strings::projectorMissing());
    }

    void aPressJustAfterTheCableWentTurnsNothingRound() {
        startWith({kLaptop, kProjector});
        FakeWindows w;
        ProjectorSetup* p = projector(&w);
        f().screens = {kLaptop};
        f().win().screensNoted();
        p->press();
        QVERIFY(!f().win().screensSwapped());
        QCOMPARE(said(), strings::projectorMissing());
        QCOMPARE(w.extended, 0);
    }

    void aMessageNeverCoversTheMenuButton() {
        startWith({kLaptop});
        const auto clear = [this] {
            f().win().toasts()->post({QStringLiteral("t"), ToastSpec::Kind::Error, strings::projectorMissing(), {}, {}, 0, {}, {}});
            const ToastHost* t = f().win().toasts();
            return t->isVisible() && !t->geometry().intersects(f().win().menu()->geometry()) && t->parentWidget()->rect().contains(t->geometry());
        };
        QVERIFY(clear());
        screensBecome({kLaptop, kProjector});
        QVERIFY(clear());
    }

    /// Its first entry would say «تجهيز» and turn the screens round.
    void anOpenMenuClosesWhenTheScreensBecomeTwo() {
        startWith({kLaptop});
        open(ids::kMenu);
        screensBecome({kLaptop, kProjector});
        QVERIFY(!find(ids::kMenu));
    }

    void withoutAProjectorOrWithoutWindowsHelpThePressSaysWhatToDo() {
        startWith({kLaptop});
        FakeWindows w;
        w.connected = 1;
        ProjectorSetup* p = projector(&w);
        p->press();
        QCOMPARE(said(), strings::projectorMissing());
        QVERIFY(!p->working());
        QCOMPARE(w.extended, 0);
        w.connected = 2;
        w.extend = [] { return false; };
        QTest::qWait(ProjectorSetup::kPressHoldMs);
        p->press();
        QTRY_VERIFY(!p->working());
        QCOMPARE(w.chooser, 1);
        QCOMPARE(said(), strings::projectorFailed());
        QVERIFY(!desk());
    }

    void theDigitsOfThePinStayWhenTheProjectorComesAndGoes() {
        startWith({kLaptop});
        QVERIFY(f().rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        auto* quit = qobject_cast<QuitDialog*>(open(ids::kQuit));
        QVERIFY(quit);
        QVERIFY(quit->pad()->typeCharacter(QStringLiteral("2")) && quit->pad()->typeCharacter(QStringLiteral("4")));
        screensBecome({kLaptop, kProjector});
        QCOMPARE(quit->window(), desk());
        QCOMPARE(quit->pad()->pin(), QStringLiteral("24"));
        screensBecome({kLaptop});
        QCOMPARE(quit->pad()->pin(), QStringLiteral("24"));
    }

    void theMenuDoesNotEndTheCounterThatRuns() {
        startWith({kLaptop, kProjector});
        Overlay* counter = open(ids::kTracker);
        auto* menu = static_cast<MenuPanel*>(open(ids::kMenu));
        const QVector<MenuEntry>& entries = menu->entries();
        for (int i = 0; i < entries.size(); ++i)
            if (entries[i].overlayId == QLatin1String(ids::kTracker)) {
                menu->activate(i);
                break;
            }
        QVERIFY(!find(ids::kMenu));
        QCOMPARE(find(ids::kTracker), counter);
    }

    void theOpenMenuDoesNotStayOverADuaWhenTheProjectorGoes() {
        startWith({kLaptop, kProjector});
        open(ids::kTracker);
        open(ids::kMenu);
        screensBecome({kLaptop});
        QVERIFY(find(ids::kTracker));
        QVERIFY(!find(ids::kMenu));
    }

    void theScreensAreLeftAloneWhileWindowsIsStillMakingUpItsMind() {
        startWith({kLaptop, kProjector});
        QSignalSpy changed(&f().win(), &MainWindow::screensChanged);
        DeskWindow* before = desk();
        f().screens = {kLaptop};
        f().win().screensNoted();
        QTest::qWait(500);
        f().screens = {};   // Windows says of no screen for a moment
        f().win().screensNoted();
        QTest::qWait(500);
        f().screens = {kLaptop, kProjector};
        f().win().screensNoted();
        QTest::qWait(static_cast<int>(screens::Settling::kSettleMs) + 500);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(desk(), before);
    }

    /// «بدّل الشاشتين»: at once, with everything that is open, and the choice is handed over to be kept.
    void swappingTurnsTheTwoWindowsRound() {
        startWith({kLaptop, kProjector});
        QVector<bool> saved;
        int reads = 0;
        f().win().setScreenChoice({[&reads] { ++reads; return true; }, [&saved](bool swapped) { saved << swapped; return common::Status::success(); }});
        open(ids::kSlideshow);
        auto* settings = static_cast<Panel*>(open(ids::kSettings));
        settings->field->setText(QStringLiteral("123"));
        DeskWindow* before = desk();
        QVERIFY(f().win().twoScreens());
        QVERIFY(!f().win().screensSwapped());
        QVERIFY(f().win().swapScreens().ok());
        QVERIFY(f().win().screensSwapped());
        QCOMPARE(f().win().geometry(), QRect(0, 0, 1280, 720));
        QCOMPARE(desk()->geometry(), QRect(1280, 0, 1024, 768));
        QCOMPARE(desk(), before);
        QCOMPARE(find(ids::kSettings), settings);
        QCOMPARE(settings->window(), desk());
        QCOMPARE(settings->geometry(), desk()->rect());
        QCOMPARE(settings->field->text(), QStringLiteral("123"));
        QCOMPARE(find(ids::kSlideshow)->window(), &f().win());
        // the projector goes and comes: one screen has nothing to swap, and then the choice holds again
        screensBecome({kLaptop});
        QVERIFY(!f().win().twoScreens());
        QCOMPARE(f().win().geometry(), QRect(0, 0, 1280, 720));
        QVERIFY(f().win().swapScreens().ok());
        screensBecome({kLaptop, kProjector});
        QCOMPARE(f().win().geometry(), QRect(0, 0, 1280, 720));
        QVERIFY(f().win().swapScreens().ok());
        QCOMPARE(f().win().geometry(), QRect(1280, 0, 1024, 768));
        QCOMPARE(saved, (QVector<bool>{true, false}));
        QCOMPARE(reads, 0);   // it was known from the start of this run
    }

    void aChoiceThatCannotBeKeptIsSaidAndTheScreensTurnRoundAllTheSame() {
        startWith({kLaptop, kProjector});
        f().win().setScreenChoice({nullptr, [](bool) { return common::Status::failure("storage.disk_full", "test"); }});
        const common::Status s = f().win().swapScreens();
        QVERIFY(!s.ok());
        QCOMPARE(QString::fromStdString(s.error().code), QStringLiteral("storage.disk_full"));
        QCOMPARE(f().win().geometry(), QRect(0, 0, 1280, 720));
    }

    void openingAndClosingTheOperatorsWindowLeavesNothingBehind() {
        startWith({kLaptop, kProjector});
        const auto count = [this] {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return f().win().findChildren<QObject*>().size();
        };
        const auto round = [this] {
            open(ids::kSettings);
            screensBecome({kLaptop});
            f().ov().forceClose(QString::fromLatin1(ids::kSettings));
            screensBecome({kLaptop, kProjector});
        };
        round();
        const int before = count();
        round();
        round();
        QCOMPARE(count(), before);
        QCOMPARE(f().win().findChildren<DeskWindow*>().size(), 1);
    }
};

QTEST_MAIN(TestAppDesk)
#include "test_app_desk.moc"
