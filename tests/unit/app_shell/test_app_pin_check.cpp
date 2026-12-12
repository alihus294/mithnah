// The quit dialog's PIN handling: the reason line of an unavailable store never reaches a PIN check (FIX-QUEUE 4), and a PIN check that
// takes time (PBKDF2, about a second on a weak PC) shows "checking", ignores more input and is dropped when the dialog closes meanwhile
// (ruling 4).
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <functional>
#include <memory>

#include "common/clock.h"
#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "security/secrets_store.h"
#include "shell/pin_pad.h"
#include "shell/quit_dialog.h"
#include "shell/strings_ar.h"
#include "storage/atomic_file.h"
#include "storage/file_ops.h"
#include "storage/memory_file_ops.h"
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
    std::unique_ptr<security::SecretsStore> store() {
        security::SecretsOptions o;
        o.pinIterations = 50;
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
        QCOMPARE(d.dlg->message(), errors::describe(storage::kErrTransient).title);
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
        QCOMPARE(d.dlg->message(), errors::describe(security::kErrUnavailable).title);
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
        QVERIFY(!d.dlg->checking());
        QCOMPARE(rig.failuresOnDisk(), 1);
        QVERIFY(d.dlg->message().contains(strings::wrongPinAttemptsLeft(4)));
        for (const QChar c : QStringLiteral("2468")) d.dlg->pad()->typeCharacter(QString(c));
        QVERIFY(d.dlg->submitPin(d.dlg->pad()->pin()));
        QCOMPARE(d.quits, 1);
    }
};

QTEST_MAIN(TestAppPinCheck)
#include "test_app_pin_check.moc"
