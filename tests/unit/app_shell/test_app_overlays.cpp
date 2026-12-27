// Key routing and the overlay stack (work order 4-1): typing in a field never reaches the slideshow; Esc closes exactly one layer; the
// close request is intercepted; the PIN gate fails closed. All through the real key path of an offscreen window.
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>

#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "security/rate_limit.h"
#include "shell/floating_menu.h"
#include "shell/idle_monitor.h"
#include "shell/pin_pad.h"
#include "shell/quit_dialog.h"
#include "shell/strings_ar.h"
#include "shell_fixture.h"
#include "text/text_layout.h"

using namespace mithnah;
using namespace mithnah::shell;
using testutil::ShellFixture;

namespace {

content::Deck makeDeck(int slides) {
    content::Deck d;
    d.id = QStringLiteral("t1");
    d.title = QStringLiteral("test");
    for (int i = 0; i < slides; ++i) {
        content::Slide s;
        s.kind = QStringLiteral("dua");
        s.ar = QStringLiteral("سطر %1").arg(i);
        d.slides.push_back(s);
    }
    return d;
}

// The slideshow's keys, through the overlay's key map (the real one lives in app/slideshow, 4-3).
class DeckOverlay : public Overlay {
public:
    DeckOverlay(appstate::AppState* st, QWidget* parent, bool withField = false)
        : Overlay(QString::fromLatin1(ids::kSlideshow), level::kSlideshow, parent), st_(st) {
        keys_.add({Qt::Key_Right, Qt::Key_Space, Qt::Key_PageDown}, QStringLiteral("next"), QStringLiteral("التالي"));
        keys_.add({Qt::Key_Left, Qt::Key_PageUp}, QStringLiteral("prev"), QStringLiteral("السابق"));
        keys_.add({Qt::Key_B, Qt::Key_Period}, QStringLiteral("blank"), QStringLiteral("إخفاء"));
        if (withField) {
            field = new QLineEdit(this);   // a "go to page" box inside the slideshow itself
            field->setGeometry(10, 10, 200, 30);
        }
    }
    const KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& a) override {
        ++handled;
        if (a == QLatin1String("next")) st_->slideshowNext();
        else if (a == QLatin1String("prev")) st_->slideshowPrev();
        else if (a == QLatin1String("blank")) st_->slideshowBlank();
        return true;
    }
    QLineEdit* field = nullptr;
    int handled = 0;

private:
    appstate::AppState* st_;
    KeyMap keys_;
};

class Panel : public Overlay {
public:
    Panel(const QString& id, int lvl, QWidget* parent, bool modal = false, bool refuseClose = false)
        : Overlay(id, lvl, parent), modal_(modal), refuse_(refuseClose) {
        search = new QLineEdit(this);
        search->setGeometry(10, 10, 300, 30);
        button = new QPushButton(QStringLiteral("x"), this);
        button->setGeometry(10, 60, 100, 30);
    }
    QString exclusiveGroup() const override { return modal_ ? QString() : QStringLiteral("panel"); }
    bool isModal() const override { return modal_; }
    bool requestClose() override { return !refuse_; }
    bool handleKey(QKeyEvent*) override {
        ++keysSeen;
        return false;
    }
    QLineEdit* search;
    QPushButton* button;
    int keysSeen = 0;

private:
    bool modal_, refuse_;
};

}  // namespace

class TestAppOverlays : public QObject {
    Q_OBJECT
private:
    static QStringList ids(ShellFixture& f) { return f.ov().openIds(); }

private slots:
    void typingInAFieldNeverReachesTheSlideshow() {
        ShellFixture f;
        f.start();
        auto& st = f.rt->state();
        QVERIFY(st.openDeck(makeDeck(3)).applied());
        auto* deck = new DeckOverlay(&st, &f.win(), /*withField=*/true);
        f.ov().open(deck);
        QCOMPARE(f.ov().top(), deck);
        // the field inside the slideshow itself has focus: Space, "b", ".", Left/Right all belong to the field
        deck->field->setFocus();
        QVERIFY(QApplication::focusWidget() == deck->field);
        f.key(Qt::Key_Space);
        f.key(Qt::Key_B);
        f.key(Qt::Key_Period);
        f.key(Qt::Key_Right);
        f.key(Qt::Key_Left);
        QCOMPARE(deck->field->text(), QStringLiteral(" b."));
        QCOMPARE(deck->handled, 0);
        QCOMPARE(st.slideshow().snapshot().page, 0);
        QVERIFY(!st.slideshow().snapshot().blanked);
        // the same keys with the focus on the overlay itself drive the slideshow
        deck->setFocus();
        f.key(Qt::Key_Right);
        QCOMPARE(st.slideshow().snapshot().page, 1);
        f.key(Qt::Key_Space);
        QCOMPARE(st.slideshow().snapshot().page, 2);
        f.key(Qt::Key_B);
        QVERIFY(st.slideshow().snapshot().blanked);
    }

    void aPanelOnTopOwnsTheKeyboardNotTheSlideshowBelow() {
        ShellFixture f;
        f.start();
        auto& st = f.rt->state();
        QVERIFY(st.openDeck(makeDeck(3)).applied());
        auto* deck = new DeckOverlay(&st, &f.win());
        f.ov().open(deck);
        auto* lib = new Panel(QString::fromLatin1(ids::kLibrary), level::kLibrary, &f.win());
        f.ov().open(lib);
        QCOMPARE(f.ov().top(), lib);
        lib->search->setFocus();
        f.key(Qt::Key_Space);
        f.key(Qt::Key_B);
        f.key(Qt::Key_Right);
        QCOMPARE(lib->search->text(), QStringLiteral(" b"));
        QCOMPARE(st.slideshow().snapshot().page, 0);
        QVERIFY(!st.slideshow().snapshot().blanked);
        QCOMPARE(deck->handled, 0);
        // a key with no field focused goes to the top overlay only
        lib->setFocus();
        f.key(Qt::Key_Right);
        QCOMPARE(lib->keysSeen, 1);
        QCOMPARE(deck->handled, 0);
    }

    void spaceOnAFocusedButtonClicksTheButtonNotTheOverlay() {
        ShellFixture f;
        f.start();
        auto* lib = new Panel(QString::fromLatin1(ids::kLibrary), level::kLibrary, &f.win());
        f.ov().open(lib);
        int clicks = 0;
        connect(lib->button, &QPushButton::clicked, this, [&clicks] { ++clicks; });
        lib->button->setFocus();
        f.key(Qt::Key_Space);
        QCOMPARE(clicks, 1);
        QCOMPARE(lib->keysSeen, 0);
    }

    void escClosesExactlyOneLayer() {
        ShellFixture f;
        f.start();
        auto& st = f.rt->state();
        QVERIFY(st.openDeck(makeDeck(2)).applied());
        auto* deck = new DeckOverlay(&st, &f.win());
        f.ov().open(deck);
        f.ov().open(new Panel(QString::fromLatin1(ids::kLibrary), level::kLibrary, &f.win()));
        // settings replaces the library (one "panel" group), the confirmation sits above settings
        f.ov().open(new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, &f.win()));
        auto* confirm = new Panel(QStringLiteral("confirm"), level::kModal, &f.win(), /*modal=*/true);
        f.ov().open(confirm);
        QCOMPARE(ids(f), (QStringList{"slideshow", "settings", "confirm"}));
        // a text field with focus does not keep Esc to itself
        confirm->search->setFocus();
        f.key(Qt::Key_Escape);
        QCOMPARE(ids(f), (QStringList{"slideshow", "settings"}));
        f.key(Qt::Key_Escape);
        QCOMPARE(ids(f), (QStringList{"slideshow"}));
        f.key(Qt::Key_Escape);
        QCOMPARE(ids(f), QStringList());
        QVERIFY(f.exits.empty());
        f.key(Qt::Key_Escape);   // nothing open: nothing happens (and the app does not quit)
        QCOMPARE(ids(f), QStringList());
        QVERIFY(f.exits.empty());
        QVERIFY(f.win().isVisible());
    }

    void autoRepeatOfEscDoesNotCloseTheWholeStack() {
        ShellFixture f;
        f.start();
        f.ov().open(new Panel(QString::fromLatin1(ids::kLibrary), level::kLibrary, &f.win()));
        f.ov().open(new Panel(QStringLiteral("confirm"), level::kModal, &f.win(), true));
        QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &f.win();
        for (int i = 0; i < 5; ++i) {
            QKeyEvent rep(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier, QString(), /*autorep=*/true);
            QApplication::sendEvent(target, &rep);
        }
        QCOMPARE(f.ov().count(), 2);
        f.key(Qt::Key_Escape);
        QCOMPARE(f.ov().count(), 1);
    }

    void stackOrderIsByLevelNotByOpeningOrder() {
        ShellFixture f;
        f.start();
        auto& st = f.rt->state();
        QVERIFY(st.openDeck(makeDeck(2)).applied());
        f.ov().open(new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, &f.win()));
        f.ov().open(new DeckOverlay(&st, &f.win()));   // opened later, but a lower level
        QCOMPARE(ids(f), (QStringList{"slideshow", "settings"}));
        QCOMPARE(f.ov().top()->overlayId(), QStringLiteral("settings"));
    }

    void anOverlayThatRefusesToCloseKeepsTheNewcomerOut() {
        ShellFixture f;
        f.start();
        f.ov().open(new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, &f.win(), false, /*refuse=*/true));
        QVERIFY(f.ov().open(new Panel(QString::fromLatin1(ids::kLibrary), level::kLibrary, &f.win())) == nullptr);
        QCOMPARE(ids(f), (QStringList{"settings"}));
        f.key(Qt::Key_Escape);   // refuses too: still open
        QCOMPARE(ids(f), (QStringList{"settings"}));
    }

    void functionKeysToggleTheirOverlayAndAModalSwallowsThem() {
        ShellFixture f;
        f.start();
        f.ov().registerFactory(QString::fromLatin1(ids::kSettings), [](QWidget* p) -> Overlay* { return new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, p); });
        f.key(Qt::Key_F3);
        QCOMPARE(ids(f), (QStringList{"settings"}));
        f.key(Qt::Key_F3);
        QCOMPARE(ids(f), QStringList());
        f.key(Qt::Key_F4);   // no factory for the library: nothing happens
        QCOMPARE(ids(f), QStringList());
        // the quit dialog is modal: F3 does not open settings behind or above it
        f.win().requestQuit();
        QCOMPARE(ids(f), (QStringList{"quit"}));
        f.key(Qt::Key_F3);
        QCOMPARE(ids(f), (QStringList{"quit"}));
    }

    /// F5 (the prayer tracker) is ignored while settings, the library, pairing or help is open (decision 7): it used to open the tracker behind
    /// them or beside them.
    void f5IsIgnoredWhileABigScreenIsOpen() {
        for (const char* big : {ids::kSettings, ids::kLibrary, ids::kPairing, ids::kHelp}) {
            ShellFixture f;
            f.start();
            f.ov().registerFactory(QString::fromLatin1(ids::kTracker), [](QWidget* p) -> Overlay* { return new Panel(QString::fromLatin1(ids::kTracker), level::kTracker, p, false); });
            f.ov().open(new Panel(QString::fromLatin1(big), level::kHelp, &f.win(), /*modal=*/false));
            f.key(Qt::Key_F5);
            QVERIFY2(!f.ov().isOpen(QString::fromLatin1(ids::kTracker)), big);
            QVERIFY2(f.ov().isOpen(QString::fromLatin1(big)), big);
            f.ov().forceClose(QString::fromLatin1(big));
            f.key(Qt::Key_F5);   // nothing big open: F5 works
            QVERIFY2(f.ov().isOpen(QString::fromLatin1(ids::kTracker)), big);
            f.key(Qt::Key_F5);   // and toggles it off again
            QVERIFY2(!f.ov().isOpen(QString::fromLatin1(ids::kTracker)), big);
        }
    }

    /// A toast stays on top of whatever screen opens after it was created.
    void aToastIsAboveEveryOverlay() {
        ShellFixture f;
        f.start();
        auto above = [&](QWidget* w) { return f.win().children().indexOf(f.win().toasts()) > f.win().children().indexOf(w); };
        auto* panel = new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, &f.win());
        f.ov().open(panel);
        QVERIFY(above(panel));
        auto* high = new Panel(QString::fromLatin1(ids::kHelp), level::kHelp, &f.win(), true);
        f.ov().open(high);
        QVERIFY(above(high));
        f.win().requestQuit();
        QVERIFY(above(f.ov().find(QString::fromLatin1(ids::kQuit))));
    }

    void escWithNoOverlayGoesToTheBaseHandlerOnly() {
        ShellFixture f;
        f.start();
        int base = 0;
        f.win().keys()->setBaseHandler([&base](QKeyEvent*) {
            ++base;
            return true;
        });
        f.key(Qt::Key_Space);
        QCOMPARE(base, 1);
        f.ov().open(new Panel(QString::fromLatin1(ids::kLibrary), level::kLibrary, &f.win()));
        f.key(Qt::Key_Space);   // an overlay is open: the wall does not get it
        QCOMPARE(base, 1);
    }

    // ---- close interception and the PIN gate -------------------------------------------------------------------------------------

    void closeRequestOpensTheConfirmationAndNeverCloses() {
        ShellFixture f;
        f.start();
        QVERIFY(!f.win().close());   // ignored
        QVERIFY(f.win().isVisible());
        QCOMPARE(ids(f), (QStringList{"quit"}));
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QCOMPARE(q->mode(), QuitDialog::Mode::Confirm);
        QVERIFY(f.exits.empty());
        // Enter cancels by default
        f.key(Qt::Key_Return);
        QCOMPARE(ids(f), QStringList());
        QVERIFY(f.exits.empty());
        // Left selects "stop", Enter confirms it
        f.win().close();
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QCOMPARE(f.exits, (std::vector<int>{0}));
    }

    void escCancelsTheQuitDialog() {
        ShellFixture f;
        f.start();
        f.win().close();
        QCOMPARE(ids(f), (QStringList{"quit"}));
        f.key(Qt::Key_Escape);
        QCOMPARE(ids(f), QStringList());
        QVERIFY(f.exits.empty());
    }

    void aWrongPinNeverQuitsAndTheRightOneDoes() {
        ShellFixture f;
        f.start();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QCOMPARE(q->mode(), QuitDialog::Mode::Pin);
        // short entry: Enter does nothing
        f.typeAscii(QStringLiteral("24"));
        f.key(Qt::Key_Return);
        QVERIFY(f.exits.empty());
        QVERIFY(q->message().isEmpty());
        f.key(Qt::Key_Backspace);
        f.key(Qt::Key_Backspace);
        QCOMPARE(q->pad()->pin(), QString());
        // wrong
        f.typeAscii(QStringLiteral("1357"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!q->checking(), 20000);   // the check runs on a worker thread now
        QVERIFY(f.exits.empty());
        QVERIFY2(!q->message().isEmpty(), "a wrong PIN must say so");
        QVERIFY2(q->message().contains(strings::wrongPinAttemptsLeft(4)), qPrintable(q->message()));
        QVERIFY2(q->message().contains(errors::describe("security.pin_wrong").hint), qPrintable(q->message()));   // UX-D1: and what to do about it
        QCOMPARE(q->pad()->pin(), QString());   // the entry is cleared
        // right, typed with an Arabic keyboard layout (Arabic-Indic digits)
        const QString indic = QString::fromUtf16(u"٢٤٦٨");
        for (int i = 0; i < 4; ++i) f.keyText(Qt::Key_2 + 2 * i, indic.mid(i, 1));
        QCOMPARE(q->pad()->pin(), QStringLiteral("2468"));
        f.key(Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(f.exits, (std::vector<int>{0}), 20000);
    }

    void lockoutBlocksEvenTheRightPin() {
        ShellFixture f;
        f.start();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        for (int i = 0; i < 12 && f.rt->secrets().pinLockedForMs() == 0; ++i) {
            q->submitPin(QStringLiteral("0000"));
            QTRY_VERIFY_WITH_TIMEOUT(!q->checking(), 20000);
        }
        QVERIFY(f.rt->secrets().pinLockedForMs() > 0);
        QVERIFY(!q->submitPin(QStringLiteral("2468")));
        QVERIFY(f.exits.empty());
        QVERIFY(!q->message().isEmpty());
    }

    void anUnreadableSecretsFileFailsClosed() {
        ShellFixture f;
        f.start({}, [](const QString& dir) {
            QFile file(dir + QStringLiteral("/secrets.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("{ this is not json");
        });
        QCOMPARE(f.rt->secrets().pinState(), security::PinState::Unavailable);
        QVERIFY(f.rt->config().update([](config::Config& c) { c.supportContact = QStringLiteral("أبو أحمد 055 123 4567"); }).ok());
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QCOMPARE(q->mode(), QuitDialog::Mode::Unavailable);
        QVERIFY(!q->message().isEmpty());
        // UX-D1: the hint, the support code and the number the owner wrote (the window gives the dialog the config's contact as it opens it)
        QVERIFY2(q->message().contains(errors::describe("security.unavailable").hint), qPrintable(q->message()));
        QVERIFY2(q->message().contains(strings::supportContactLine(QStringLiteral("أبو أحمد 055 123 4567"))), qPrintable(q->message()));
        f.key(Qt::Key_Return);   // "try again" re-reads: still unreadable
        f.typeAscii(QStringLiteral("1234"));
        f.key(Qt::Key_Return);
        QVERIFY(f.exits.empty());
        QVERIFY(f.ov().isOpen(QStringLiteral("quit")));
    }

    /// Ruling 811: the contact is read when the dialog opens, never kept from the start of the app: written while the app runs, it is in the next quit dialog.
    void theQuitDialogReadsTheContactWhenItOpensNotWhenTheAppStarted() {
        ShellFixture f;
        f.start({}, [](const QString& dir) {
            QFile file(dir + QStringLiteral("/secrets.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("{ this is not json");
        });
        const QString first = QStringLiteral("أبو أحمد 055 123 4567"), second = QStringLiteral("أبو محمد 077 765 4321");
        QVERIFY(f.rt->config().update([&](config::Config& c) { c.supportContact = first; }).ok());
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QVERIFY2(q->message().contains(strings::supportContactLine(first)), qPrintable(q->message()));
        f.key(Qt::Key_Escape);   // the dialog closes; the app goes on
        QVERIFY(!f.ov().isOpen(QStringLiteral("quit")));
        QVERIFY(f.rt->config().update([&](config::Config& c) { c.supportContact = second; }).ok());
        f.win().close();
        q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QVERIFY2(q->message().contains(strings::supportContactLine(second)), qPrintable(q->message()));
        QVERIFY(!q->message().contains(first));
    }

    void theLauncherQuitPathNeedsNoPin() {
        ShellFixture f;
        f.start();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().quitNow(76);
        QCOMPARE(f.exits, (std::vector<int>{76}));
        QVERIFY(f.win().quitting());
        f.win().close();   // once quitting, a close is accepted
    }

    // ---- toasts, idle -----------------------------------------------------------------------------------------------------------

    void toastNewestWinsAndSameKeyRefreshes() {
        ShellFixture f;
        f.start();
        auto& t = *f.win().toasts();
        ToastSpec a;
        a.key = QStringLiteral("a");
        a.title = QStringLiteral("أ");
        a.durationMs = 60000;
        t.post(a);
        QVERIFY(t.isShowing());
        QCOMPARE(t.currentKey(), QStringLiteral("a"));
        ToastSpec b = a;
        b.key = QStringLiteral("b");
        t.post(b);
        QCOMPARE(t.currentKey(), QStringLiteral("b"));
        b.title = QStringLiteral("ب");
        t.post(b);   // same key: refreshed, still one toast
        QCOMPARE(t.current()->title, QStringLiteral("ب"));
        t.dismiss(QStringLiteral("a"));   // not the visible one: no effect
        QVERIFY(t.isShowing());
        t.dismiss(QStringLiteral("b"));
        QVERIFY(!t.isShowing());
    }

    void toastTimesOutClickDismissesAndActionRuns() {
        ShellFixture f;
        f.start();
        auto& t = *f.win().toasts();
        ToastSpec s;
        s.key = QStringLiteral("k");
        s.title = QStringLiteral("رسالة");
        s.durationMs = 80;
        t.post(s);
        QTRY_VERIFY_WITH_TIMEOUT(!t.isShowing(), 2000);
        s.durationMs = 0;
        t.post(s);
        QTest::qWait(150);
        QVERIFY(t.isShowing());   // sticky
        QVERIFY(t.remainingMs() < 0);
        QTest::mouseClick(&t, Qt::LeftButton, Qt::NoModifier, QPoint(t.width() / 2, t.height() / 2));
        QVERIFY(!t.isShowing());
        bool undone = false;
        s.actionLabel = QStringLiteral("تراجع");
        s.action = [&undone] { undone = true; };
        t.post(s);
        QTest::mouseClick(&t, Qt::LeftButton, Qt::NoModifier, QPoint(40, t.height() / 2));
        QVERIFY(undone);
        QVERIFY(!t.isShowing());
    }

    void friendlyErrorsComeFromTheCatalogue() {
        const ToastSpec s = ErrorPresenter::specFor("security.pin_wrong", -1, QString());
        const errors::ErrorInfo info = errors::describe("security.pin_wrong");
        QVERIFY(!info.title.isEmpty());
        QCOMPARE(s.title, info.title);
        QCOMPARE(s.hint, info.hint);
        QCOMPARE(s.kind, ToastSpec::Kind::Error);
        QVERIFY(s.footer.contains(errors::supportNumberText(info.supportNumber)));
        QVERIFY2(s.footer.contains(QChar(0x2066)) && s.footer.contains(QChar(0x2069)), "the Latin support number is an LTR isolate");
        // an unknown code still gives a friendly toast (9000), never a developer message
        const ToastSpec u = ErrorPresenter::specFor("nope.unknown", -1, QString());
        QVERIFY(!u.title.isEmpty());
        QVERIFY(u.footer.contains(QStringLiteral("9000")));
    }

    /// Ruling 901: a key does not bring the mouse pointer back over a dua; the mouse does.
    void aKeyDoesNotWakeTheWatchOfThePointer() {
        IdleMonitor mon;
        mon.install();
        QWidget w;
        w.show();
        IdleWatch* any = mon.watch(60);
        IdleWatch* pointer = mon.watchPointer(60);
        QTRY_VERIFY_WITH_TIMEOUT(any->idle() && pointer->idle(), 2000);
        QTest::keyClick(&w, Qt::Key_Left);
        QVERIFY(!any->idle());
        QVERIFY(pointer->idle());
        QTest::mouseClick(&w, Qt::LeftButton);
        QVERIFY(!pointer->idle());
    }

    void idleWatchFiresOnceAndWakesOnActivity() {
        IdleMonitor mon;
        IdleWatch* w = mon.watch(60);
        QSignalSpy idle(w, &IdleWatch::becameIdle), active(w, &IdleWatch::becameActive);
        QTRY_COMPARE_WITH_TIMEOUT(idle.count(), 1, 2000);
        QVERIFY(w->idle());
        QTest::qWait(150);
        QCOMPARE(idle.count(), 1);   // once, not repeatedly
        mon.noteActivity();
        QCOMPARE(active.count(), 1);
        QVERIFY(!w->idle());
        w->setHeld(true);
        QTest::qWait(200);
        QVERIFY2(!w->idle(), "a held watch (a focused field) never idles");
    }

    // ---- ruling 168: the floating menu from the keyboard --------------------------------------------------------------------------------

    void theMenuOpensWithF2AndTheArrowsAndEnterReachPairingAndQuit() {
        ShellFixture f;
        f.start();
        for (const char* id : {ids::kSettings, ids::kPairing})
            f.ov().registerFactory(QString::fromLatin1(id), [id](QWidget* parent) -> Overlay* { return new Panel(QString::fromLatin1(id), level::kSettings, parent); });
        f.key(Qt::Key_F2);
        auto* menu = qobject_cast<MenuPanel*>(f.ov().top());
        QVERIFY2(menu, "F2 opens the menu with nothing else open");
        QCOMPARE(menu->entries().size(), 3);   // settings, pairing, quit (the others have no factory here)
        QCOMPARE(menu->selected(), 0);
        f.key(Qt::Key_Up);
        QCOMPARE(menu->selected(), 0);   // stops at the first row
        f.key(Qt::Key_Down);
        QCOMPARE(menu->selected(), 1);
        f.key(Qt::Key_Return);
        QVERIFY2(f.ov().isOpen(QString::fromLatin1(ids::kPairing)), "Enter opens the selected entry");
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(ids::kMenu)));
        f.key(Qt::Key_Escape);
        QCOMPARE(f.ov().count(), 0);
        // quit: the last row, danger-coloured, reached with the arrows only
        f.key(Qt::Key_F2);
        menu = qobject_cast<MenuPanel*>(f.ov().top());
        QVERIFY(menu);
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Down);   // past the end stays on the last row
        QCOMPARE(menu->selected(), 2);
        f.key(Qt::Key_Enter);   // the keypad Enter too
        QVERIFY(qobject_cast<QuitDialog*>(f.ov().top()));
        QVERIFY(f.exits.empty());   // a confirmation, never a quit
    }

    void f2IsIgnoredBehindAScreenAndClosesTheMenuItself() {
        ShellFixture f;
        f.start();
        f.ov().registerFactory(QString::fromLatin1(ids::kSettings), [](QWidget* parent) -> Overlay* { return new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, parent); });
        f.ov().open(QString::fromLatin1(ids::kSettings));
        f.key(Qt::Key_F2);
        QVERIFY2(!f.ov().isOpen(QString::fromLatin1(ids::kMenu)), "the menu would open behind the settings");
        f.ov().closeTop();
        f.key(Qt::Key_F2);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(ids::kMenu)));
        f.key(Qt::Key_F2);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(ids::kMenu)));
    }

    void theMenuKeysAreInTheKeyTablesSoHelpListsThem() {
        ShellFixture f;
        f.start();
        bool f2 = false;
        for (const KeyBinding& b : f.win().keys()->globalBindings())
            if (b.key == Qt::Key_F2 && !b.descriptionAr.isEmpty()) f2 = true;
        QVERIFY(f2);
        f.key(Qt::Key_F2);
        auto* menu = qobject_cast<MenuPanel*>(f.ov().top());
        QVERIFY(menu && menu->keyMap());
        QStringList actions;
        for (const KeyBinding& b : menu->keyMap()->bindings()) {
            actions << b.action;
            QVERIFY2(!b.descriptionAr.isEmpty(), qPrintable(b.action));
        }
        QVERIFY(actions.contains(QStringLiteral("prev")) && actions.contains(QStringLiteral("next")) && actions.contains(QStringLiteral("choose")));
    }

    // ---- idle close (ruling 146): the overlay manager closes what nobody touches, with a fake clock so the tests take no time ----------------

    void aPanelClosesAfterTenMinutesWithoutInput_data() {
        QTest::addColumn<QString>("id");
        QTest::addColumn<int>("level");
        QTest::addColumn<bool>("modal");
        QTest::newRow("settings") << QStringLiteral("settings") << int(level::kSettings) << false;
        QTest::newRow("library") << QStringLiteral("library") << int(level::kLibrary) << false;
        QTest::newRow("favourites") << QStringLiteral("favourites") << int(level::kLibrary) << false;
        QTest::newRow("pairing") << QStringLiteral("pairing") << 97 << false;
        QTest::newRow("help") << QStringLiteral("help") << int(level::kHelp) << false;
        QTest::newRow("time panel") << QStringLiteral("time-panel") << int(level::kSettings) << false;
        QTest::newRow("a dialog (PIN pad, confirmation)") << QStringLiteral("some-dialog") << int(level::kModal) << true;
    }
    void aPanelClosesAfterTenMinutesWithoutInput() {
        QFETCH(QString, id);
        QFETCH(int, level);
        QFETCH(bool, modal);
        ShellFixture f;
        f.start();
        qint64 now = 1000;
        f.ov().setIdleClock([&] { return now; });
        QSignalSpy idleClosed(&f.ov(), &OverlayManager::idleClosed);
        f.ov().open(new Panel(id, level, &f.win(), modal));
        QVERIFY(f.ov().isOpen(id));
        now += 10 * 60 * 1000 - 1;
        f.ov().idleCheck();
        QVERIFY2(f.ov().isOpen(id), "nine minutes fifty-nine seconds is not idle yet");
        now += 1;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(id));
        QCOMPARE(f.ov().count(), 0);   // the quiet moment an update or the weekly restart waits for
        QCOMPARE(idleClosed.size(), 1);
        QCOMPARE(idleClosed.first().first().toString(), id);
    }

    void theQuitDialogClosesAndAnUnfinishedPinIsDiscarded() {
        ShellFixture f;
        f.start();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QCOMPARE(q->mode(), QuitDialog::Mode::Pin);
        f.typeAscii(QStringLiteral("24"));
        QCOMPARE(q->pad()->pin(), QStringLiteral("24"));
        now = 10 * 60 * 1000 - 1000;
        f.key(Qt::Key_Backspace);   // a key at 9:59 restarts the ten minutes
        f.key('2');
        now += 9 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().isOpen(QString::fromLatin1(ids::kQuit)), "a key press at 9:59 moved the deadline");
        now += 61 * 1000;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(ids::kQuit)));
        QVERIFY(f.exits.empty());   // closing the dialog never quits
        f.win().close();            // a new dialog starts with an empty pad: nothing of the half-typed PIN survived
        auto* again = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(again && again != q);
        QCOMPARE(again->pad()->pin(), QString());
    }

    /// UX-D10 guards, green before the recovery card exists (rulings 620, 635 d and e, 636). The quit dialog draws its own pad, so it is asked
    /// separately from the settings and pairing gates: the keyboard is the pad's from the start, and Enter submits the typed digits and opens
    /// nothing, also after a wrong PIN.
    void digitsAndEnterSubmitThePinInTheQuitDialog() {
        ShellFixture f;
        f.start();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QCOMPARE(q->mode(), QuitDialog::Mode::Pin);
        f.typeAscii(QStringLiteral("1357"));
        QCOMPARE(q->pad()->pin(), QStringLiteral("1357"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(q->message().contains(strings::wrongPinAttemptsLeft(security::kPinMaxFailures - 1)), 20000);
        QCOMPARE(q->pad()->pin(), QString());
        QCOMPARE(ids(f), (QStringList{"quit"}));   // Enter opened nothing
        QVERIFY(f.exits.empty());
        f.typeAscii(QStringLiteral("2468"));
        f.key(Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(f.exits, (std::vector<int>{0}), 20000);
    }

    /// It goes after the ten minutes of every panel, to the millisecond, also when the store is unreadable. A card opened from it has to go by
    /// the same rule.
    void anIdleQuitPromptClosesAfterTenMinutes_data() {
        QTest::addColumn<bool>("readable");
        QTest::newRow("PIN asked") << true;
        QTest::newRow("store unreadable") << false;
    }
    void anIdleQuitPromptClosesAfterTenMinutes() {
        QFETCH(bool, readable);
        ShellFixture f;
        f.start({}, [readable](const QString& dir) {
            if (readable) return;
            QFile file(dir + QStringLiteral("/secrets.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("{ this is not json");
        });
        if (readable) QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        QCOMPARE(q->mode(), readable ? QuitDialog::Mode::Pin : QuitDialog::Mode::Unavailable);
        QCOMPARE(f.ov().idleTimeoutFor(q), qint64(10 * 60 * 1000));
        now = 10 * 60 * 1000 - 1;
        f.ov().idleCheck();
        QCOMPARE(ids(f), (QStringList{"quit"}));
        now += 1;
        f.ov().idleCheck();
        QCOMPARE(ids(f), QStringList());
        QVERIFY(f.exits.empty());
    }

    /// UX-D10 (rulings 634, 635 e, 664): the quit dialog offers the way back from a forgotten PIN where it asks for one or cannot read the store, and
    /// only when the app has the card. The keys reach the button only while no digit is typed; the mouse at any time.
    void theQuitDialogOffersTheForgottenPinCard() {
        ShellFixture f;
        f.start();
        auto quit = [&f] {
            f.win().close();
            return qobject_cast<QuitDialog*>(f.ov().top());
        };
        QuitDialog* q = quit();
        QVERIFY(q);
        QVERIFY(!q->helpOffered());   // no PIN, nothing forgotten
        f.ov().closeTop();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        q = quit();
        QVERIFY(!q->helpOffered());   // no card in this app: no button that opens nothing
        QVERIFY(q->helpButton().isNull());
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Return);
        QCOMPARE(ids(f), (QStringList{"quit"}));
        f.ov().closeTop();

        f.ov().registerFactory(QString::fromLatin1(ids::kPinHelp), [](QWidget* parent) -> Overlay* { return new Panel(QString::fromLatin1(ids::kPinHelp), level::kCritical, parent, true); });
        q = quit();
        QVERIFY(q->helpOffered());
        QVERIFY(q->rect().contains(q->helpButton()));
        for (int k : {int(Qt::Key_Down), int(Qt::Key_Tab)}) {
            QVERIFY(!q->helpSelected());
            f.key(k);
            QVERIFY(q->helpSelected());
            f.key(Qt::Key_Return);
            QCOMPARE(ids(f), (QStringList{"quit", "pin-help"}));   // above the dialog it was opened from
            f.ov().closeTop();
            QCOMPARE(f.ov().top(), static_cast<Overlay*>(q));
            f.key(Qt::Key_Up);
        }
        // a digit takes the selection away, and Enter belongs to the digits, also after Down and Tab
        f.key(Qt::Key_Down);
        f.typeAscii(QStringLiteral("1357"));
        QVERIFY(!q->helpSelected());
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Tab);
        QVERIFY(!q->helpSelected());
        // the mouse opens it with digits typed
        QTest::mouseClick(q, Qt::LeftButton, Qt::NoModifier, q->helpButton().center());
        QCOMPARE(ids(f), (QStringList{"quit", "pin-help"}));
        f.ov().closeTop();
        QCOMPARE(q->pad()->pin(), QStringLiteral("1357"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(q->message().contains(strings::wrongPinAttemptsLeft(security::kPinMaxFailures - 1)), 20000);   // the first attempt: the card counted none
        QCOMPARE(ids(f), (QStringList{"quit"}));
        QVERIFY(f.exits.empty());
    }

    /// A click on the button while a PIN is being checked is kept: the card opens when the answer is "no", never over an app that is quitting.
    void theForgottenPinCardWaitsForACheck_data() {
        QTest::addColumn<bool>("right");
        QTest::newRow("wrong PIN") << false;
        QTest::newRow("right PIN") << true;
    }
    void theForgottenPinCardWaitsForACheck() {
        QFETCH(bool, right);
        ShellFixture f;
        f.start();
        f.ov().registerFactory(QString::fromLatin1(ids::kPinHelp), [](QWidget* parent) -> Overlay* { return new Panel(QString::fromLatin1(ids::kPinHelp), level::kCritical, parent, true); });
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        std::function<void(const security::PinResult&)> finish;
        q->setPinChecker([&finish](const QString&, std::function<void(const security::PinResult&)> done) { finish = std::move(done); });
        (void)q->submitPin(QStringLiteral("1357"));
        QVERIFY(q->checking());
        QTest::mouseClick(q, Qt::LeftButton, Qt::NoModifier, q->helpButton().center());
        QCOMPARE(ids(f), (QStringList{"quit"}));
        security::PinResult r;
        r.outcome = right ? security::PinOutcome::Granted : security::PinOutcome::Wrong;
        r.attemptsLeft = 4;
        finish(r);
        QCOMPARE(ids(f).contains(QStringLiteral("pin-help")), !right);
        QTRY_COMPARE(f.exits.size(), size_t(right ? 1 : 0));
        QCOMPARE(ids(f).contains(QStringLiteral("pin-help")), !right);
    }

    /// The three buttons and their labels fit at every size and text size of the order, with the pad and without it.
    void theQuitDialogWithTheHelpButtonFits() {
        QVERIFY(fonts::loadUiFont().ok());
        for (const bool readable : {true, false}) {
            ShellFixture f;
            f.start({}, [readable](const QString& dir) {
                if (readable) return;
                QFile file(dir + QStringLiteral("/secrets.json"));
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write("{ this is not json");
            });
            f.ov().registerFactory(QString::fromLatin1(ids::kPinHelp), [](QWidget*) -> Overlay* { return nullptr; });
            if (readable) QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
            f.win().close();
            auto* q = qobject_cast<QuitDialog*>(f.ov().top());
            QVERIFY(q && q->helpOffered());
            for (const char* textSize : {"normal", "large", "x-large"})
                for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                    f.rt->host().theme.setTextSize(QLatin1String(textSize));
                    q->resize(size);
                    const QString what = QStringLiteral("%1 %2 readable %3").arg(QLatin1String(textSize)).arg(size.width()).arg(readable);
                    const QRect help = q->helpButton();
                    QVERIFY2(q->rect().contains(help) && help.height() >= 44, qPrintable(what));
                    const theme::Metrics m = f.rt->host().theme.metrics(size);
                    const int smallest = static_cast<int>(m.textPx(24));
                    QVERIFY2(text::layoutText(strings::pinHelp(), text::uiStyle(smallest), help.width()).lineCount() == 1, qPrintable(what));
                }
        }
    }

    /// The quit dialog's keys are as large as those of the settings' PIN panel: at 1280x720 digits of 44 design px and «مسح» of 32, at every text size.
    void theQuitDialogsKeysAreLargeAt720p() {
        ShellFixture f;
        f.start();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().resize(1280, 720);
        QCoreApplication::processEvents();
        f.win().close();
        auto* q = qobject_cast<QuitDialog*>(f.ov().top());
        QVERIFY(q);
        for (const char* textSize : {"normal", "large", "x-large"}) {
            f.rt->host().theme.setTextSize(QLatin1String(textSize));
            QCOMPARE(q->window()->size(), QSize(1280, 720));
            q->grab();   // the pad takes its place at a paint
            const theme::Metrics m = f.rt->host().theme.metrics(QSize(1280, 720));
            QVERIFY2(q->pad()->digitPx() >= static_cast<int>(m.textPx(PinPad::kDigitDesign)), textSize);
            QVERIFY2(q->pad()->backspacePx() >= static_cast<int>(m.textPx(PinPad::kBackspaceDesign)), textSize);
        }
    }

    void theSlideshowAndTheTrackerWaitThreeHoursAndReturnToTheWall() {
        for (const char* id : {ids::kSlideshow, ids::kTracker}) {
            ShellFixture f;
            f.start();
            qint64 now = 0;
            f.ov().setIdleClock([&] { return now; });
            f.ov().open(new Panel(QString::fromLatin1(id), QString::fromLatin1(id) == QLatin1String(ids::kTracker) ? level::kTracker : level::kSlideshow, &f.win()));
            now = 3 * 3600 * 1000 - 1000;
            f.ov().idleCheck();
            QVERIFY2(f.ov().isOpen(QString::fromLatin1(id)), id);   // a panel would be long gone; wall content stays
            f.ov().noteActivity();                                   // a page turn (a phone command, a key)
            now += 3 * 3600 * 1000 - 1;
            f.ov().idleCheck();
            QVERIFY2(f.ov().isOpen(QString::fromLatin1(id)), id);
            now += 1;
            f.ov().idleCheck();
            QVERIFY2(!f.ov().isOpen(QString::fromLatin1(id)), id);
            QCOMPARE(f.ov().count(), 0);   // back on the prayer wall
        }
    }

    void aPanelOverASlideshowClosesFirstAndTheSlideshowKeepsItsLongerTime() {
        ShellFixture f;
        f.start();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        f.ov().open(new Panel(QString::fromLatin1(ids::kSlideshow), level::kSlideshow, &f.win(), /*modal=*/true));   // modal: no exclusive group
        f.ov().open(new Panel(QStringLiteral("settings"), level::kSettings, &f.win()));
        now = 10 * 60 * 1000;
        f.ov().idleCheck();
        QCOMPARE(f.ov().openIds(), QStringList{QString::fromLatin1(ids::kSlideshow)});
    }

    void mouseAndKeyInputRestartTheClockAndTheMenuAndOnboardingNeverIdleOut() {
        ShellFixture f;
        f.start();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        f.ov().open(new Panel(QStringLiteral("settings"), level::kSettings, &f.win()));
        f.ov().open(new Panel(QString::fromLatin1(ids::kOnboarding), level::kOnboarding, &f.win(), /*modal=*/true));
        f.ov().open(new Panel(QString::fromLatin1(ids::kMenu), level::kMenu, &f.win(), /*modal=*/true));   // last: the window closes the menu when another opens
        now = 9 * 60 * 1000;
        QTest::mouseClick(f.win().windowHandle(), Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        now = 18 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().isOpen(QStringLiteral("settings")), "a click at nine minutes moved the deadline");
        now = 19 * 60 * 1000 + 1;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
        QVERIFY(f.ov().isOpen(QString::fromLatin1(ids::kMenu)));
        QVERIFY(f.ov().isOpen(QString::fromLatin1(ids::kOnboarding)));
        now = 100 * 3600 * 1000;
        f.ov().idleCheck();
        QCOMPARE(f.ov().count(), 2);
    }

    void aScreenCanSayNotNowAndTheManagerAsksAgainAMinuteLater() {
        class Busy : public Panel {
        public:
            using Panel::Panel;
            bool idleCloseBlocked() const override { return busy; }
            bool busy = true;
        };
        ShellFixture f;
        f.start();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        auto* p = new Busy(QStringLiteral("settings"), level::kSettings, &f.win());
        f.ov().open(p);
        now = 10 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().isOpen(QStringLiteral("settings")), "unsaved typed text: never closed");
        now += 3 * 3600 * 1000;
        f.ov().idleCheck();
        QVERIFY(f.ov().isOpen(QStringLiteral("settings")));
        p->busy = false;   // saved or discarded
        now += 30 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().isOpen(QStringLiteral("settings")), "asked again only a minute after the last refusal");
        now += 31 * 1000;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
    }

    void aGlobalBlockerAndARefusingOverlayDelayTheCloseButNeverLoseIt() {
        ShellFixture f;
        f.start();
        qint64 now = 0;
        bool consent = true;
        f.ov().setIdleClock([&] { return now; });
        f.ov().setIdleBlocker([&] { return consent; });   // a running Windows consent prompt or the place confirmation
        f.ov().open(new Panel(QStringLiteral("settings"), level::kSettings, &f.win()));
        f.ov().open(new Panel(QStringLiteral("dialog"), level::kModal, &f.win(), /*modal=*/true, /*refuseClose=*/true));
        now = 11 * 60 * 1000;
        f.ov().idleCheck();
        QCOMPARE(f.ov().count(), 2);   // the prompt is running
        consent = false;
        now += 61 * 1000;
        f.ov().idleCheck();
        QVERIFY2(!f.ov().isOpen(QStringLiteral("settings")), "settings closes once the prompt is over");
        QVERIFY2(f.ov().isOpen(QStringLiteral("dialog")), "a dialog that refuses to close stays");
    }

    void theRealTimerClosesAnIdlePanelOnItsOwn() {
        ShellFixture f;
        f.start();
        OverlayManager::IdlePolicy pol;
        pol.panelMs = 80;
        pol.retryMs = 40;
        f.ov().setIdlePolicy(pol);
        QSignalSpy idleClosed(&f.ov(), &OverlayManager::idleClosed);
        f.ov().open(new Panel(QStringLiteral("settings"), level::kSettings, &f.win()));
        QTRY_COMPARE_WITH_TIMEOUT(idleClosed.size(), 1, 3000);
        QCOMPARE(f.ov().count(), 0);
    }

    // ---- ruling 701: an auto-repeated Enter or Space never activates anything ----

    /// The wall, a screen's own keys, and a focused button each get a held Enter and a held Space once; the arrows and the letters repeat.
    /// Before the change: six times each, except the button's Space, which Qt itself gives once.
    void aHeldEnterOrSpaceActsOnce() {
        ShellFixture f;
        f.start();
        int base = 0;
        f.win().keys()->setBaseHandler([&base](QKeyEvent*) {
            ++base;
            return true;
        });
        f.hold(Qt::Key_Space);
        QCOMPARE(base, 1);
        f.hold(Qt::Key_Return);
        f.hold(Qt::Key_Enter);
        QCOMPARE(base, 3);
        auto& st = f.rt->state();
        QVERIFY(st.openDeck(makeDeck(3)).applied());
        auto* deck = new DeckOverlay(&st, &f.win());
        f.ov().open(deck);
        f.hold(Qt::Key_Space);
        QCOMPARE(deck->handled, 1);
        f.hold(Qt::Key_Right);
        QCOMPARE(deck->handled, 7);   // a guard: fast paging stays
        f.hold(Qt::Key_B);
        QCOMPARE(deck->handled, 13);  // a guard
        auto* panel = new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, &f.win());
        f.ov().open(panel);
        int clicks = 0;
        connect(panel->button, &QPushButton::clicked, this, [&clicks] { ++clicks; });
        panel->button->setDefault(true);   // Enter presses it
        panel->button->setFocus();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(panel->button));
        f.hold(Qt::Key_Return);
        QCOMPARE(clicks, 1);
        f.hold(Qt::Key_Space);
        QCOMPARE(clicks, 2);
    }
    /// In a text field a held Space types, and a held Enter breaks lines where lines can be broken; where Enter means "done" it is said once.
    /// Before the change: "done" six times. The rest is a guard.
    void aHeldKeyStillTypesInATextField() {
        ShellFixture f;
        f.start();
        auto* panel = new Panel(QString::fromLatin1(ids::kSettings), level::kSettings, &f.win());
        auto* lines = new QPlainTextEdit(panel);
        lines->setGeometry(10, 100, 300, 200);
        f.ov().open(panel);
        int done = 0;
        connect(panel->search, &QLineEdit::returnPressed, this, [&done] { ++done; });
        panel->search->setFocus();
        f.hold(Qt::Key_Space);
        QCOMPARE(panel->search->text(), QString(6, QLatin1Char(' ')));
        f.hold(Qt::Key_Return);
        QCOMPARE(done, 1);
        lines->setFocus();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(lines));
        f.hold(Qt::Key_Return);
        QCOMPARE(lines->blockCount(), 7);
        f.hold(Qt::Key_Space);
        QVERIFY(lines->toPlainText().endsWith(QString(6, QLatin1Char(' '))));
    }
    /// Row 6.8 and G39: the wait of the PIN lock says «حاول مرة أخرى» and the number agrees with its noun (G48's helper).
    void theLockMessageAgreesTheMinutesAndSaysTryAgain() {
        QCOMPARE(strings::lockedForMinutes(1), QStringLiteral("انتظر دقيقة واحدة ثم حاول مرة أخرى"));
        QCOMPARE(strings::lockedForMinutes(2), QStringLiteral("انتظر دقيقتين ثم حاول مرة أخرى"));
        QCOMPARE(strings::lockedForMinutes(5), QStringLiteral("انتظر ٥ دقائق ثم حاول مرة أخرى"));
        QCOMPARE(strings::lockedForMinutes(10), QStringLiteral("انتظر ١٠ دقائق ثم حاول مرة أخرى"));
        QCOMPARE(strings::lockedForMinutes(11), QStringLiteral("انتظر ١١ دقيقة ثم حاول مرة أخرى"));
        QCOMPARE(strings::lockedForMinutes(15), QStringLiteral("انتظر ١٥ دقيقة ثم حاول مرة أخرى"));
    }

    /// The Enter that asks to stop the app, or that answers "no", says nothing to the screen that comes next.
    /// Before the change: the second dialog, whose default is "no", is closed by the same held key.
    void aHeldEnterAnswersTheQuitDialogOnce() {
        ShellFixture f;
        f.start();
        f.win().close();
        QCOMPARE(ids(f), (QStringList{"quit"}));
        f.sendKey(QEvent::KeyPress, Qt::Key_Return, false);   // "no"
        QCOMPARE(ids(f), QStringList());
        f.win().close();
        f.repeatKey(Qt::Key_Return);
        f.repeatKey(Qt::Key_Space);
        QCOMPARE(ids(f), (QStringList{"quit"}));
        f.sendKey(QEvent::KeyRelease, Qt::Key_Return, false);
        f.key(Qt::Key_Left);
        f.hold(Qt::Key_Return);
        QCOMPARE(f.exits, (std::vector<int>{0}));
    }
};

QTEST_MAIN(TestAppOverlays)
#include "test_app_overlays.moc"
