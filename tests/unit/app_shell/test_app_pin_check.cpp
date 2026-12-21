// The quit dialog's PIN handling: the reason line of an unavailable store never reaches a PIN check (FIX-QUEUE 4), and a PIN check that
// takes time (PBKDF2, about a second on a weak PC) shows "checking", ignores more input and is dropped when the dialog closes meanwhile
// (ruling 4).
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QTest>
#include <QThreadPool>
#include <QTimer>

#include <functional>
#include <memory>

#include "common/clock.h"
#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "security/secrets_store.h"
#include "shell/error_presenter.h"
#include "shell/pin_pad.h"
#include "shell/quit_dialog.h"
#include "shell/secrets_status.h"
#include "shell/strings_ar.h"
#include "storage/atomic_file.h"
#include "storage/file_ops.h"
#include "storage/memory_file_ops.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/theme_controller.h"

using namespace mithnah;
using namespace mithnah::shell;
using Op = storage::MemoryFileOps::Op;

namespace {

const QString kPath = QStringLiteral("/data/secrets.json");

struct Rig {
    std::unique_ptr<storage::MemoryFileOps> fs = std::make_unique<storage::MemoryFileOps>();
    common::FakeClock clock{common::UtcMs{1767225600000LL}};
    std::unique_ptr<storage::DurableFiles> df = std::make_unique<storage::DurableFiles>(*fs);
    std::unique_ptr<security::SecretsStore> store(int iterations = 50) {
        security::SecretsOptions o;
        o.pinIterations = iterations;
        return std::make_unique<security::SecretsStore>(*df, kPath, clock, security::systemRandom(), o);
    }
    int failuresOnDisk() {
        const auto bytes = fs->readAll(kPath);
        if (!bytes) return -1;
        return QJsonDocument::fromJson(bytes.value()).object().value(QStringLiteral("pinFailuresUtcMs")).toArray().size();
    }
};

struct Dialog {
    theme::ThemeController theme;
    QWidget host;
    int quits = 0;
    QuitDialog* dlg = nullptr;
    /// `show = false`: only the constructor's refreshMode() runs (showing the dialog runs it once more, which reads the store again).
    explicit Dialog(security::SecretsStore* s, bool show = true) {
        host.resize(1280, 720);
        dlg = new QuitDialog(s, &theme, [this] { ++quits; }, &host);
        dlg->setGeometry(host.rect());
        if (!show) return;
        host.show();
        dlg->show();
    }
};

/// A store whose PBKDF2 takes a visible time (400,000 rounds: well over 40 ms even natively), with the PIN 2468 set.
struct SlowRig {
    Rig rig;
    std::unique_ptr<security::SecretsStore> s;
    SlowRig() {
        s = rig.store(400000);
        if (!s->load().ok() || !s->setPin(QStringLiteral("2468"), QString()).granted()) qFatal("slow rig setup failed");
    }
};
void typeAndSubmit(Dialog& d, const QString& pin) {
    for (const QChar c : pin) d.dlg->pad()->typeCharacter(QString(c));
    d.dlg->submitPin(d.dlg->pad()->pin());
}

}  // namespace

class TestAppPinCheck : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    // ---- FIX-QUEUE 4: the reason line is not a PIN check -----------------------------------------------------------------------------

    void fetchingTheUnavailableMessageNeverCountsAnAttempt() {
        Rig rig;
        {
            auto s = rig.store();
            QVERIFY(s->load().ok());
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        }
        QCOMPARE(rig.failuresOnDisk(), 0);
        auto s = rig.store();
        // the first read fails (a lock), the second works: the old code asked authorize(QString()) for the message, which then read the
        // file, found a PIN and counted an empty guess
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1);
        Dialog d(s.get(), false);
        QCOMPARE(d.dlg->mode(), QuitDialog::Mode::Unavailable);
        // UX-D1: the title and the hint, and no support lines: «the file is busy» mends itself within a minute, and nobody is sent to the support for it (reviewer)
        const errors::ErrorInfo busy = errors::describe(storage::kErrTransient);
        QCOMPARE(d.dlg->message(), ErrorPresenter::panelText(storage::kErrTransient, ErrorPresenter::Help::OnTheSpot, QString()));
        QCOMPARE(d.dlg->message(), busy.title + QLatin1Char('\n') + busy.hint);
        QVERIFY(!d.dlg->message().contains(strings::supportCodeLabel()));
        QVERIFY(d.dlg->message().startsWith(busy.title + QLatin1Char('\n') + busy.hint));
        QCOMPARE(rig.failuresOnDisk(), 0);
        QCOMPARE(s->pinLockedForMs(), std::int64_t(0));
        d.dlg->retry();   // the lock is gone: the dialog now asks for the PIN, still with no attempt counted
        QCOMPARE(d.dlg->mode(), QuitDialog::Mode::Pin);
        QCOMPARE(rig.failuresOnDisk(), 0);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());   // all five attempts are still there
    }

    void aBrokenFileReadsAsUnavailableWithoutAnyAttempt() {
        Rig rig;
        rig.fs->putDurable(kPath, QByteArray("{ not json"));
        auto s = rig.store();
        Dialog d(s.get());
        QCOMPARE(d.dlg->mode(), QuitDialog::Mode::Unavailable);
        // UX-D1: the hint is on the screen, and so are the support code and whom to call (none registered: the installer's line)
        const errors::ErrorInfo info = errors::describe(security::kErrUnavailable);
        QVERIFY(d.dlg->message().contains(info.title));
        QVERIFY2(d.dlg->message().contains(info.hint), qPrintable(d.dlg->message()));
        QVERIFY(d.dlg->message().contains(ErrorPresenter::supportFooter(security::kErrUnavailable, QString())));
        QVERIFY(d.dlg->message().contains(strings::supportContactAskInstaller()));
        QCOMPARE(d.dlg->message(), ErrorPresenter::panelText(security::kErrUnavailable, ErrorPresenter::Help::CallSupport, QString()));
    }

    // ---- ruling 4: a check that takes time -------------------------------------------------------------------------------------------

    /// The progress dots fill from the right: the first digit is the rightmost dot (Arabic reads from the right).
    void theProgressDotsFillFromTheRight() {
        theme::ThemeController theme;
        QWidget host;
        host.resize(600, 900);
        PinPad pad(&theme, &host);
        pad.resize(600, 900);
        for (int i = 0; i + 1 < PinPad::kMaxDigits; ++i) QVERIFY2(pad.dotCenter(i).x() > pad.dotCenter(i + 1).x(), qPrintable(QString::number(i)));
        QVERIFY(pad.dotCenter(0).x() > pad.width() / 2);
        QVERIFY(pad.dotCenter(PinPad::kMaxDigits - 1).x() < pad.width() / 2);
    }

    void thePadIgnoresEverythingWhileChecking() {
        theme::ThemeController theme;
        QWidget host;
        PinPad pad(&theme, &host);
        QVERIFY(pad.typeCharacter(QStringLiteral("1")));
        pad.setChecking(true);
        QVERIFY(pad.checking());
        QVERIFY(!pad.typeCharacter(QStringLiteral("2")));
        pad.backspace();
        pad.clear();
        QCOMPARE(pad.pin(), QStringLiteral("1"));
        pad.setChecking(false);
        QVERIFY(pad.typeCharacter(QStringLiteral("2")));
        QCOMPARE(pad.pin(), QStringLiteral("12"));
    }

    void aSlowCheckShowsCheckingIgnoresInputAndFinishesOnce() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
        Dialog d(s.get());
        QCOMPARE(d.dlg->mode(), QuitDialog::Mode::Pin);
        std::function<void(const security::PinResult&)> finish;
        int started = 0;
        d.dlg->setPinChecker([&](const QString& pin, std::function<void(const security::PinResult&)> done) {
            QCOMPARE(pin, QStringLiteral("2468"));
            ++started;
            finish = std::move(done);
        });
        for (const QChar c : QStringLiteral("2468")) d.dlg->pad()->typeCharacter(QString(c));
        QVERIFY(!d.dlg->submitPin(d.dlg->pad()->pin()));
        QVERIFY(d.dlg->checking());
        QCOMPARE(d.dlg->message(), strings::pinChecking());
        // more input, a second submit and a click on "stop" meanwhile do nothing
        QVERIFY(!d.dlg->pad()->typeCharacter(QStringLiteral("9")));
        QVERIFY(!d.dlg->submitPin(QStringLiteral("2468")));
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        d.dlg->handleKey(&enter);
        QCOMPARE(started, 1);
        QCOMPARE(d.quits, 0);
        security::PinResult ok;
        ok.outcome = security::PinOutcome::Granted;
        finish(ok);
        QCOMPARE(d.quits, 1);
        QVERIFY(!d.dlg->checking());
    }

    void aWrongAnswerEndsCheckingAndClearsThePad() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
        Dialog d(s.get());
        std::function<void(const security::PinResult&)> finish;
        d.dlg->setPinChecker([&](const QString&, std::function<void(const security::PinResult&)> done) { finish = std::move(done); });
        for (const QChar c : QStringLiteral("1357")) d.dlg->pad()->typeCharacter(QString(c));
        d.dlg->submitPin(d.dlg->pad()->pin());
        security::PinResult wrong;
        wrong.outcome = security::PinOutcome::Wrong;
        wrong.code = security::kErrPinWrong;
        wrong.attemptsLeft = 4;
        finish(wrong);
        QVERIFY(!d.dlg->checking());
        QCOMPARE(d.dlg->pad()->pin(), QString());
        QVERIFY(d.dlg->message().contains(strings::wrongPinAttemptsLeft(4)));
        // UX-D1: after the title and the attempts left, what to do about it
        QVERIFY2(d.dlg->message().contains(errors::describe(security::kErrPinWrong).hint), qPrintable(d.dlg->message()));
        QVERIFY(!d.dlg->message().contains(strings::supportCodeLabel()));   // under a keypad the support lines give way (see messageForPinResult)
        QCOMPARE(d.quits, 0);
        QVERIFY(d.dlg->pad()->typeCharacter(QStringLiteral("1")));   // typing works again
    }

    void aGrantedAnswerAfterTheDialogClosedNeverQuits() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
        Dialog d(s.get());
        std::function<void(const security::PinResult&)> finish;
        d.dlg->setPinChecker([&](const QString&, std::function<void(const security::PinResult&)> done) { finish = std::move(done); });
        for (const QChar c : QStringLiteral("2468")) d.dlg->pad()->typeCharacter(QString(c));
        d.dlg->submitPin(d.dlg->pad()->pin());
        QVERIFY(d.dlg->checking());
        d.dlg->aboutToClose();   // the operator pressed Esc / "cancel" during the check
        security::PinResult ok;
        ok.outcome = security::PinOutcome::Granted;
        finish(ok);
        QCOMPARE(d.quits, 0);
    }

    void anAnswerAfterTheDialogWasDeletedIsHarmless() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
        auto d = std::make_unique<Dialog>(s.get());
        std::function<void(const security::PinResult&)> finish;
        d->dlg->setPinChecker([&](const QString&, std::function<void(const security::PinResult&)> done) { finish = std::move(done); });
        for (const QChar c : QStringLiteral("2468")) d->dlg->pad()->typeCharacter(QString(c));
        d->dlg->submitPin(d->dlg->pad()->pin());
        const int* quits = &d->quits;
        Q_UNUSED(quits);
        d.reset();   // window and dialog gone
        security::PinResult ok;
        ok.outcome = security::PinOutcome::Granted;
        finish(ok);   // must not touch the dead dialog
    }

    void theDefaultCheckIsTheStoresOwnAndCountsOnce() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
        Dialog d(s.get());
        for (const QChar c : QStringLiteral("1357")) d.dlg->pad()->typeCharacter(QString(c));
        QVERIFY(!d.dlg->submitPin(d.dlg->pad()->pin()));
        QTRY_VERIFY_WITH_TIMEOUT(!d.dlg->checking(), 20000);   // the check runs on a worker thread; the answer is queued back
        QCOMPARE(rig.failuresOnDisk(), 1);
        QVERIFY(d.dlg->message().contains(strings::wrongPinAttemptsLeft(4)));
        for (const QChar c : QStringLiteral("2468")) d.dlg->pad()->typeCharacter(QString(c));
        QVERIFY(!d.dlg->submitPin(d.dlg->pad()->pin()));
        QTRY_COMPARE_WITH_TIMEOUT(d.quits, 1, 20000);
        QCOMPARE(rig.failuresOnDisk(), 0);
    }

    // ---- rulings 67/68: PBKDF2 on a worker, the UI thread keeps running ------------------------------------------------------------

    void theUiThreadKeepsRunningWhileThePinIsChecked() {
        SlowRig r;
        Dialog d(r.s.get());
        int ticks = 0;
        QTimer timer;
        timer.setInterval(5);
        connect(&timer, &QTimer::timeout, [&] { ++ticks; });
        timer.start();
        typeAndSubmit(d, QStringLiteral("2468"));
        QVERIFY(d.dlg->checking());   // old behaviour: authorize() ran to the end inside submitPin(), so this was already over
        QCOMPARE(d.quits, 0);
        QElapsedTimer t;
        t.start();
        while (d.quits == 0 && t.elapsed() < 30000) QTest::qWait(5);
        QCOMPARE(d.quits, 1);
        QVERIFY2(ticks >= 8, qPrintable(QStringLiteral("the main thread ticked only %1 times during the check").arg(ticks)));
    }

    void closingTheDialogDuringTheCheckFreesTheStoreAndNeverQuits() {
        SlowRig r;
        Dialog d(r.s.get());
        typeAndSubmit(d, QStringLiteral("2468"));
        QVERIFY(d.dlg->checking());
        d.dlg->aboutToClose();   // Esc during the check
        // the place is free at once, although the worker is still running
        security::PinCheckStart again = r.s->beginPinCheck();
        QVERIFY2(again.job.has_value(), "the closed dialog left the store busy");
        again = security::PinCheckStart();
        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(50);
        QCOMPARE(d.quits, 0);
        QVERIFY(!d.dlg->checking());
        QCOMPARE(r.rig.failuresOnDisk(), 0);   // nothing was counted for the dropped check
    }

    void aDialogDeletedOrAppQuittingDuringTheCheckIsHarmless() {
        SlowRig r;
        auto d = std::make_unique<Dialog>(r.s.get());
        typeAndSubmit(*d, QStringLiteral("2468"));
        QVERIFY(d->dlg->checking());
        d.reset();   // the window (and so the dialog and its worker handle) goes while PBKDF2 runs
        QVERIFY2(r.s->beginPinCheck().job.has_value(), "a deleted dialog left the store busy");
        QThreadPool::globalInstance()->waitForDone();   // what leaving the process would wait for: the one running PBKDF2
        QTest::qWait(50);
        QCOMPARE(r.rig.failuresOnDisk(), 0);
    }

    void aChangeOfTheStoreDuringTheCheckAsksToTryAgainAndCountsNothing() {
        SlowRig r;
        Dialog d(r.s.get());
        typeAndSubmit(d, QStringLiteral("2468"));
        QVERIFY(d.dlg->checking());
        QVERIFY(r.s->load().ok());   // every load() makes a running check stale
        QTRY_VERIFY_WITH_TIMEOUT(!d.dlg->checking(), 30000);
        QCOMPARE(d.quits, 0);   // even though 2468 is right, a stale check grants nothing
        QCOMPARE(d.dlg->message(), strings::pinCheckAgain());
        QCOMPARE(r.rig.failuresOnDisk(), 0);
        // and the next try works
        typeAndSubmit(d, QStringLiteral("2468"));
        QTRY_COMPARE_WITH_TIMEOUT(d.quits, 1, 30000);
    }

    void aCheckThatIsAlreadyRunningElsewhereSaysBusyAndCountsNothing() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
        Dialog d(s.get());
        security::PinCheckStart other = s->beginPinCheck();   // another gate holds the one place
        QVERIFY(other.job.has_value());
        typeAndSubmit(d, QStringLiteral("2468"));
        QVERIFY(!d.dlg->checking());   // answered at once: nothing to wait for
        QCOMPARE(d.dlg->message(), strings::pinCheckBusy());
        QCOMPARE(d.quits, 0);
        QCOMPARE(rig.failuresOnDisk(), 0);
        other = security::PinCheckStart();   // the other gate closed: the place is free again
        typeAndSubmit(d, QStringLiteral("2468"));
        QTRY_COMPARE_WITH_TIMEOUT(d.quits, 1, 20000);
    }

    void aStoreWrittenByANewerVersionSaysSo() {
        Rig rig;
        rig.fs->putDurable(kPath, QByteArray("{\"schema\":2,\"devices\":[]}"));
        auto s = rig.store();
        Dialog d(s.get());
        QCOMPARE(d.dlg->mode(), QuitDialog::Mode::Unavailable);
        const errors::ErrorInfo info = errors::describe(security::kErrReadOnly);
        QVERIFY(d.dlg->message().contains(info.title));
        QVERIFY2(d.dlg->message().contains(info.hint), qPrintable(d.dlg->message()));   // UX-D1: not the title alone
        QCOMPARE(secretsUnavailableMessage(s.get()), d.dlg->message());
        QCOMPARE(secretsUnavailableMessage(s.get()), ErrorPresenter::panelText(security::kErrReadOnly, ErrorPresenter::Help::CallSupport, QString()));
    }

    /// UX-D1: a store that cannot be used sends the person to the support, so the screen says whom to call: the contact the owner passes, or none registered.
    void theMessageOfAStoreThatCannotBeUsedSaysWhomToCall() {
        Rig rig;
        rig.fs->putDurable(kPath, QByteArray("{ not json"));
        auto s = rig.store();
        Dialog d(s.get());
        QCOMPARE(d.dlg->mode(), QuitDialog::Mode::Unavailable);
        QVERIFY(d.dlg->message().contains(strings::supportContactAskInstaller()));
        d.dlg->setSupportContact(QStringLiteral("0770 123 4567"));
        QVERIFY2(d.dlg->message().contains(strings::supportContactLine(QStringLiteral("0770 123 4567"))), qPrintable(d.dlg->message()));
        QVERIFY(!d.dlg->message().contains(strings::supportContactAskInstaller()));
        QVERIFY(d.dlg->message().contains(errors::describe(security::kErrUnavailable).hint));
        QCOMPARE(secretsUnavailableMessage(s.get(), QStringLiteral("0770 123 4567")), d.dlg->message());
        d.dlg->setSupportContact(QString());   // cleared: back to «none registered»
        QVERIFY(d.dlg->message().contains(strings::supportContactAskInstaller()));
    }

    /// UX-D1: the longer message (title, hint, support code, whom to call) never pushes the keypad or a button out of the window, at the three window sizes and
    /// the three text sizes. The line «٤ إلى ٨ أرقام» gives way first, then the prompt where there is no keypad, then the keypad down to its floor; the message
    /// itself stays whole, above the buttons and the keypad.
    void theLongestMessagesFitTheWindowAtEveryWindowAndTextSize() {
        // 0: the newer app's file (no keypad); 1: a wrong PIN under the keypad; 2: a store that cannot save or answer under the keypad (title, hint, support code, whom
        // to call: the longest text a keypad ever carries)
        for (const int variant : {0, 1, 2}) {
            const bool unavailable = variant == 0;
            Rig rig;
            if (unavailable) rig.fs->putDurable(kPath, QByteArray("{\"schema\":2,\"devices\":[]}"));   // the newer app's file: hint of two sentences
            auto s = rig.store();
            if (!unavailable) {
                QVERIFY(s->load().ok());
                QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
            }
            Dialog d(s.get());
            d.dlg->setHelpOffered(true);   // the wider card with three buttons
            std::function<void(const security::PinResult&)> finish;
            d.dlg->setSupportContact(QStringLiteral("أبو أحمد الحاج عبد الله 055 123 4567"));   // the longest line the unavailable message can carry
            // the keypad's height in the idle dialog at each window and text size: the figure of the pictures the keys were approved with (ruling 814), taken from the
            // present layout and not guessed
            QHash<QString, int> idlePad;
            for (const char* textSize : {"normal", "large", "x-large"}) {
                d.theme.setTextSize(QLatin1String(textSize));
                for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                    d.host.resize(size);
                    d.dlg->resize(size);
                    idlePad.insert(QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height()), unavailable ? 0 : d.dlg->padRect().height());
                }
            }
            if (!unavailable) {
                const theme::Metrics m720 = d.theme.metrics(QSize(1280, 720));
                QVERIFY2(idlePad.value(QStringLiteral("x-large 1280x720")) >= static_cast<int>(m720.px(QuitDialog::kPadFloor)), "the idle keypad is never under its floor");
            }
            if (!unavailable) {
                d.dlg->setPinChecker([&](const QString&, std::function<void(const security::PinResult&)> done) { finish = std::move(done); });
                for (const QChar c : QStringLiteral("1357")) d.dlg->pad()->typeCharacter(QString(c));
                d.dlg->submitPin(d.dlg->pad()->pin());
                security::PinResult wrong;
                wrong.outcome = variant == 2 ? security::PinOutcome::StorageError : security::PinOutcome::Wrong;
                wrong.code = variant == 2 ? storage::kErrIo : security::kErrPinWrong;
                wrong.attemptsLeft = 4;
                finish(wrong);
            }
            const QString hint = errors::describe(unavailable ? security::kErrReadOnly : variant == 2 ? storage::kErrIo : security::kErrPinWrong).hint;
            if (variant == 2) QVERIFY2(d.dlg->message().contains(strings::supportCodeLabel()), qPrintable(d.dlg->message()));
            QVERIFY2(d.dlg->message().contains(hint), qPrintable(d.dlg->message()));
            for (const char* textSize : {"normal", "large", "x-large"}) {
                d.theme.setTextSize(QLatin1String(textSize));
                for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                    d.host.resize(size);
                    d.dlg->resize(size);
                    const QString what = QStringLiteral("%1 %2x%3 %4: card %5 message %6 pad %7")
                                             .arg(unavailable ? QStringLiteral("unavailable") : variant == 2 ? QStringLiteral("storage") : QStringLiteral("wrong"), QString::number(size.width()), QString::number(size.height()),
                                                  QLatin1String(textSize), QString::number(d.dlg->cardRect().height()), QString::number(d.dlg->messageRect().height()),
                                                  QString::number(d.dlg->padRect().height()));
                    const QRect window(QPoint(0, 0), size), card = d.dlg->cardRect();
                    QVERIFY2(window.contains(card), qPrintable(what));
                    QVERIFY2(card.contains(d.dlg->primaryButton()) && card.contains(d.dlg->cancelButton()) && !d.dlg->primaryButton().intersects(d.dlg->cancelButton()), qPrintable(what));
                    QVERIFY2(card.contains(d.dlg->helpButton()), qPrintable(what));
                    // the message is whole: its box is as tall as its lines, it stays in the card and ends above the buttons
                    const theme::Metrics m = d.theme.metrics(size);
                    // the message is whole where there is no keypad; under a keypad the title with the attempts left always stays and the hint gives way last
                    const QString shown = unavailable ? d.dlg->message() : d.dlg->message().section(QLatin1Char('\n'), 0, 0);
                    const text::LaidText laid = text::layoutText(shown, text::uiStyle(static_cast<int>(m.textPx(theme::type::kSmall))), d.dlg->messageRect().width());
                    QVERIFY2(d.dlg->messageRect().height() >= laid.height(), qPrintable(what));
                    QVERIFY2(card.contains(d.dlg->messageRect()) && d.dlg->messageRect().bottom() < d.dlg->primaryButton().top(), qPrintable(what));
                    if (!unavailable) {
                        QVERIFY2(card.contains(d.dlg->padRect()) && d.dlg->padRect().top() > d.dlg->messageRect().bottom() && d.dlg->padRect().bottom() < d.dlg->primaryButton().top(),
                                 qPrintable(what));
                        QVERIFY2(d.dlg->padRect().height() >= static_cast<int>(m.px(QuitDialog::kPadFloor)), qPrintable(what));
                        // the keys are never smaller than in the idle dialog (ruling 814): the hint, not the keypad, gives way
                        const QString key = QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height());
                        QVERIFY2(d.dlg->padRect().height() >= idlePad.value(key), qPrintable(what + QStringLiteral(": idle ") + QString::number(idlePad.value(key))));
                    }
                }
            }
        }
    }

    /// Row 30 of 1.0.4 (ruling 844), the quit dialog as the gate's panel: storage.corrupt (1005) and config.migration_failed (6008) have a hint that asks nothing,
    /// so their instruction is the line of whom to call. Under the keypad the hint and the support code give way before it, and the title and that line stay, at
    /// every window and text size; the keys are never smaller than idle (ruling 814). Before the change the dialog fell from the whole message straight to its title.
    void underTheKeypadTheCallLineOutlastsTheHint() {
        for (const char* code : {storage::kErrCorrupt, "config.migration_failed"}) {
            for (const QString& contact : {QString(), QStringLiteral("055 123 4567")}) {
                Rig rig;
                auto s = rig.store();
                QVERIFY(s->load().ok());
                QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
                Dialog d(s.get());
                d.dlg->setHelpOffered(true);
                d.dlg->setSupportContact(contact);
                QHash<QString, int> idlePad;
                for (const char* textSize : {"normal", "large", "x-large"}) {
                    d.theme.setTextSize(QLatin1String(textSize));
                    for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                        d.host.resize(size);
                        d.dlg->resize(size);
                        idlePad.insert(QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height()), d.dlg->padRect().height());
                    }
                }
                std::function<void(const security::PinResult&)> finish;
                d.dlg->setPinChecker([&](const QString&, std::function<void(const security::PinResult&)> done) { finish = std::move(done); });
                for (const QChar c : QStringLiteral("1357")) d.dlg->pad()->typeCharacter(QString(c));
                d.dlg->submitPin(d.dlg->pad()->pin());
                QVERIFY(finish);
                security::PinResult failed;
                failed.outcome = security::PinOutcome::StorageError;
                failed.code = code;
                finish(failed);
                const QString call = ErrorPresenter::contactLine(contact, false);
                QVERIFY2(!call.isEmpty() && d.dlg->message().endsWith(QStringLiteral("\n") + call), qPrintable(d.dlg->message()));   // the last paragraph (ErrorPresenter::panelText)
                const QString kept = errors::describe(code).title + QLatin1Char('\n') + call;
                for (const char* textSize : {"normal", "large", "x-large"}) {
                    d.theme.setTextSize(QLatin1String(textSize));
                    for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                        d.host.resize(size);
                        d.dlg->resize(size);
                        const QString key = QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height());
                        const QString what = QStringLiteral("%1 contact '%2' %3").arg(QLatin1String(code), contact, key);
                        const theme::Metrics m = d.theme.metrics(size);
                        const text::LaidText laid = text::layoutText(kept, text::uiStyle(static_cast<int>(m.textPx(theme::type::kSmall))), d.dlg->messageRect().width());
                        QVERIFY2(d.dlg->messageRect().height() >= laid.height(), qPrintable(what + QStringLiteral(": the title and the call line are in the box")));
                        const QRect card = d.dlg->cardRect();
                        QVERIFY2(QRect(QPoint(0, 0), size).contains(card), qPrintable(what));
                        QVERIFY2(card.contains(d.dlg->messageRect()) && d.dlg->messageRect().bottom() < d.dlg->padRect().top(), qPrintable(what));
                        QVERIFY2(d.dlg->padRect().height() >= idlePad.value(key), qPrintable(what + QStringLiteral(": idle ") + QString::number(idlePad.value(key))));
                        if (size == QSize(1280, 720) && QLatin1String(textSize) == QLatin1String("x-large")) {
                            // the case of the row: the whole message does not fit here, and what is drawn keeps the call line and lets the hint go
                            const QString drawn = d.dlg->messageShown();
                            QVERIFY2(drawn != d.dlg->message(), qPrintable(what + QStringLiteral(": nothing gave way")));
                            QVERIFY2(drawn.contains(call), qPrintable(what + QStringLiteral(": ") + drawn));
                            QVERIFY2(!drawn.contains(errors::describe(code).hint), qPrintable(what + QStringLiteral(": ") + drawn));
                        }
                    }
                }
            }
        }
    }

    void aUsableStoreHasNoUnavailableReason() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->load().ok());
        QCOMPARE(secretsUnavailableCode(s.get()), std::string());
        QVERIFY(secretsUnavailableMessage(s.get()).isEmpty());
    }
};

QTEST_MAIN(TestAppPinCheck)
#include "test_app_pin_check.moc"
