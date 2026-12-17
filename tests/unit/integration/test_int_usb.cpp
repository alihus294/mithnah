// The USB stick at the wall (decision 1; rulings 76, 132): the forgotten-PIN marker and update packages, each a question answered by the
// wall's own keyboard or mouse only, and "no" by itself after five minutes without input (rulings 373, 374). Nothing is ever written to the
// stick.
#include <QtTest>

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "app_fixture.h"
#include "integration/strings_ar.h"
#include "place_confirm/confirm_overlay.h"
#include "integration/usb_prompt.h"
#include "integration/usb_watch.h"
#include "shell/overlay_manager.h"
#include "text/arabic_digits.h"
#include "wall/prayer_instants.h"
#include "../update/update_test_support.h"

using namespace mithnah;
using namespace mithnah::integration;
using namespace testutil;

namespace {

/// A list of removable roots the test controls (empty until it "puts the stick in").
struct Sticks {
    std::shared_ptr<QStringList> roots = std::make_shared<QStringList>();
    std::function<QStringList()> fn() const { return [r = roots] { return *r; }; }
};

UsbPrompt* prompt(App& a) { return qobject_cast<UsbPrompt*>(a.win().overlays()->top()); }

/// Ruling 435: an Enter counts only a second after the card appeared; the test's clock is put past that second at once.
void pastTheGuard(UsbPrompt* p) {
    auto t = std::make_shared<qint64>(0);
    p->setGuardClock([t] { return *t; });
    *t = UsbPrompt::kClickGuardMs;
}

void key(App& a, Qt::Key k) { QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : &a.win(), k); }

QMap<QString, QByteArray> stickFiles(const QString& dir) {
    QMap<QString, QByteArray> out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        QFile r(f);
        if (r.open(QIODevice::ReadOnly)) out.insert(f, r.readAll());
    }
    return out;
}

}  // namespace

class TestIntUsb : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

    App::Options options(const Sticks& s) {
        App::Options o = App::defaults();
        o.integration.usbRoots = s.fn();
        o.integration.usbPollMs = 30;
        o.integration.update.trusted = update::test::trustA();
        return o;
    }

private slots:
    void initTestCase() {
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), full_.path() + QStringLiteral("/data"));
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), full_.path() + QStringLiteral("/tz"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), full_.filePath(QStringLiteral("content.pack"))));
    }

    /// Ruling 132 through the wall: the marker, Enter, and the PIN is gone; the paired phone stays; the stick is untouched.
    void theMarkerResetsThePinAfterEnter_data() {
        QTest::addColumn<bool>("enter");
        QTest::addColumn<bool>("gateOpen");
        QTest::newRow("Enter") << true << false;
        QTest::newRow("Esc") << false << false;
        QTest::newRow("Enter, the settings asking for the forgotten PIN") << true << true;
        QTest::newRow("Esc, the settings asking for the forgotten PIN") << false << true;
    }
    void theMarkerResetsThePinAfterEnter() {
        QFETCH(bool, enter);
        QFETCH(bool, gateOpen);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QVERIFY(a.rt->secrets().addDevice(QStringLiteral("جوال الإمام")).ok());
        QTest::qWait(100);   // the drives already in are looked at first
        if (gateOpen) {   // the operator is in front of the PIN pad and does not know the PIN
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            QTest::qWait(50);
        }
        const auto before = stickFiles(stick.path());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        key(a, enter ? Qt::Key_Return : Qt::Key_Escape);   // to whatever has the focus, as a real key would go
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), enter ? security::PinState::NotSet : security::PinState::Set);
        // after the reset no gate is left asking for a PIN that no longer exists; without it, the gate is still there
        if (gateOpen) QCOMPARE(a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kSettings)), !enter);
        QCOMPARE(a.rt->secrets().devices().size(), 1);
        QCOMPARE(stickFiles(stick.path()), before);
        QCOMPARE(a.exits, std::vector<int>());
        // the same stick left in asks nothing again; taken out and put in, it asks again
        QTest::qWait(150);
        QVERIFY(!prompt(a));
        if (!enter) {
            s.roots->clear();
            QTest::qWait(100);
            *s.roots << stick.path();
            QTRY_VERIFY(prompt(a));
        }
    }
    /// Rulings 373, 374 (they amend ruling 146 for the USB question): a key or a mouse movement keeps the question open, however long the
    /// operator takes; after five minutes with neither it answers "no", exactly once, and closes. It never answers "yes" by itself, the panel
    /// under it keeps its own idle time, and the same stick asks again only when it is put in again.
    void aQuestionAnswersNoAfterFiveMinutesWithoutInput() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QTest::qWait(100);
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kSettings)));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        QCOMPARE(ov.idleTimeoutFor(prompt(a)), UsbPrompt::kCloseAfterMs);
        // twenty minutes at the question, with a key or a mouse movement every four: it stays
        for (int i = 0; i < 5; ++i) {
            *clock += UsbPrompt::kCloseAfterMs - 60 * 1000;
            if (i % 2 == 0) {
                key(a, Qt::Key_A);   // swallowed by the question, counted as input
            } else {
                QMouseEvent move(QEvent::MouseMove, QPointF(40 + i, 40), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(prompt(a), &move);
            }
            ov.idleCheck();
            QVERIFY(prompt(a));
            QVERIFY(spy.isEmpty());
        }
        // then nobody touches anything
        *clock += UsbPrompt::kCloseAfterMs - 1;
        ov.idleCheck();
        QVERIFY(prompt(a));
        QVERIFY(spy.isEmpty());
        *clock += 1;
        ov.idleCheck();
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);   // "no": the PIN stays
        QVERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSettings)));   // the panel's own ten minutes are not up
        // hours later: nothing more is answered and the stick left in asks nothing
        for (int i = 0; i < 3; ++i) {
            *clock += ov.idlePolicy().panelMs + ov.idlePolicy().retryMs;
            ov.idleCheck();
        }
        QTest::qWait(150);
        QVERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
        QCOMPARE(a.exits, std::vector<int>());
        // taken out and put in again, it asks again
        s.roots->clear();
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
    }
    /// Two questions from one stick (the PIN marker and a package): each gets its own five minutes from the moment it is on the screen, each
    /// answers "no" once, and nothing says "yes" without a person.
    void queuedQuestionsEachGetTheirOwnTime() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        auto answers = std::make_shared<QList<bool>>();
        QStringList titles;
        *s.roots << stick.path();
        for (int n = 0; n < 2; ++n) {
            QTRY_VERIFY(prompt(a));
            QPointer<UsbPrompt> p = prompt(a);
            QVERIFY(!titles.contains(p->title()));
            titles << p->title();
            connect(p, &UsbPrompt::answered, this, [answers](bool yes) { answers->append(yes); });
            *clock += 2 * 60 * 1000;   // the time the earlier question took does not count for this one
            ov.idleCheck();
            *clock += UsbPrompt::kCloseAfterMs - 2 * 60 * 1000 - 1;
            ov.idleCheck();
            QCOMPARE(prompt(a), p.data());
            QCOMPARE(answers->size(), n);
            *clock += 1;
            ov.idleCheck();
            QCOMPARE(answers->size(), n + 1);
            QVERIFY(!ov.isOpen(QString::fromLatin1(UsbPrompt::kId)) || prompt(a) != p.data());
            QTRY_VERIFY(p.isNull());
        }
        QTest::qWait(150);
        QVERIFY(!prompt(a));
        QCOMPARE(*answers, (QList<bool>{false, false}));
        QVERIFY(titles.at(1).contains(QStringLiteral("99.0.0")));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
        QVERIFY(a.integration->updates()->status().phase != settings::UpdateStatus::Phase::Ready);
    }
    /// The large «نعم» and «لا» buttons take the mouse; the keys stand beside them by their Arabic names. A click on «نعم» in the first second
    /// after the card appeared is not taken as an answer.
    void eachButtonAnswersWithTheMouse_data() {
        QTest::addColumn<bool>("yes");
        QTest::newRow("نعم") << true;
        QTest::newRow("لا") << false;
    }
    void eachButtonAnswersWithTheMouse() {
        QFETCH(bool, yes);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QPointer<UsbPrompt> p = prompt(a);
        auto clock = std::make_shared<qint64>(5000);
        p->setGuardClock([clock] { return *clock; });   // the guard counts from now, on the test's clock
        QSignalSpy spy(p.data(), &UsbPrompt::answered);
        QVERIFY(!p->yesButton().isEmpty() && !p->noButton().isEmpty());
        QVERIFY(p->yesButton().left() > p->noButton().left());   // right to left: «نعم» at the right
        QVERIFY(p->rect().contains(p->yesButton()) && p->rect().contains(p->noButton()));
        if (yes) {   // too soon after the card appeared: the click is ignored, up to the last millisecond of the guard
            QTest::mouseClick(p.data(), Qt::LeftButton, Qt::NoModifier, p->yesButton().center());
            *clock += UsbPrompt::kClickGuardMs - 1;
            QTest::mouseClick(p.data(), Qt::LeftButton, Qt::NoModifier, p->yesButton().center());
            QCoreApplication::processEvents();
            QVERIFY(p);
            QCOMPARE(prompt(a), p.data());
            QVERIFY(spy.isEmpty());
            *clock += 1;
        }
        QTest::mouseClick(p.data(), Qt::LeftButton, Qt::NoModifier, (yes ? p->yesButton() : p->noButton()).center());
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), yes);
        QCOMPARE(a.rt->secrets().pinState(), yes ? security::PinState::NotSet : security::PinState::Set);
    }
    /// Ruling 144's bound: quitting while a USB question is on the screen ends within 2 s and answers nothing.
    void quittingDuringAQuestionDoesNotWait() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        auto a = std::make_unique<App>(full_.path(), data.path(), options(s));
        QVERIFY(a->settled());
        QVERIFY(a->rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(*a));
        QSignalSpy spy(prompt(*a), &UsbPrompt::answered);
        QElapsedTimer t;
        t.start();
        a->win().quitNow(0);
        QCOMPARE(a->exits, std::vector<int>{0});
        QCOMPARE(a->rt->secrets().pinState(), security::PinState::Set);
        a.reset();   // the runtime and the integration go, as at the end of main()
        QVERIFY2(t.elapsed() < 2000, qPrintable(QString::number(t.elapsed())));
        for (const QList<QVariant>& args : spy) QVERIFY(!args.at(0).toBool());   // never "yes" on the way out
    }
    /// Ruling 76: a secrets store that cannot be read (every gate denied) is reset from the stick too; the wall then has no PIN.
    void anUnreadableStoreIsResetToo() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("secrets.json")), "{ not json");
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
    }
    /// Without a PIN the marker means nothing: no question.
    void noPinNoQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        *s.roots << stick.path();
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTest::qWait(200);
        QVERIFY(!prompt(a));
    }
    /// An update package on the stick: verified off the UI thread, asked, staged on Enter, never on Esc; the stick stays as it was.
    void aPackageIsAskedAndStagedOnEnter_data() {
        QTest::addColumn<bool>("enter");
        QTest::newRow("Enter") << true;
        QTest::newRow("Esc") << false;
    }
    void aPackageIsAskedAndStagedOnEnter() {
        QFETCH(bool, enter);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App::Options o = options(s);
        o.integration.update.runAsync = {};   // the real worker threads: the scan and the staging off the UI thread
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const auto before = stickFiles(stick.path());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QVERIFY(prompt(a)->title().contains(QStringLiteral("99.0.0")));
        pastTheGuard(prompt(a));
        key(a, enter ? Qt::Key_Return : Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        using P = settings::UpdateStatus::Phase;
        if (enter) {
            QTRY_COMPARE(a.integration->updates()->status().phase, P::Ready);
            QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
        } else {
            QTest::qWait(200);
            QVERIFY(a.integration->updates()->status().phase != P::Ready);
        }
        QCOMPARE(stickFiles(stick.path()), before);
        QCOMPARE(a.exits, std::vector<int>());   // staged, armed only at a quiet moment under the launcher
    }
    /// Ruling 231b: inside a prayer window (10 minutes before to 30 after a prayer, the rule the update waits by) the question says the update
    /// comes after the prayer; outside it keeps «بعد دقيقة تقريبًا». Both sides of both edges of dhuhr's window, a minute away from each edge.
    void theUpdateTextFollowsThePrayerWindow_data() {
        QTest::addColumn<qint64>("fromDhuhrMs");
        QTest::addColumn<bool>("inside");
        constexpr qint64 min = 60 * 1000;
        QTest::newRow("11 minutes before dhuhr") << -11 * min << false;
        QTest::newRow("9 minutes before dhuhr") << -9 * min << true;
        QTest::newRow("29 minutes after dhuhr") << 29 * min << true;
        QTest::newRow("31 minutes after dhuhr") << 31 * min << false;
    }
    void theUpdateTextFollowsThePrayerWindow() {
        QFETCH(qint64, fromDhuhrMs);
        QFETCH(bool, inside);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        // the wall's own dhuhr on the test's day, read from a first start
        std::int64_t dhuhr = 0;
        {
            Sticks none;
            App first(full_.path(), data.path(), options(none));
            QVERIFY(first.settled());
            const auto day = wall::prayerDayFor(first.rt->config().config(), first.wall().data(), common::CivilDate{2026, 12, 12}).day;
            QVERIFY(day);
            dhuhr = day->dhuhr.ms;
        }
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App::Options o = options(s);
        o.now = dhuhr + fromDhuhrMs;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QCOMPARE(a.integration->updates()->insidePrayerWindowNow(), inside);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbUpdateBody(inside));
        QCOMPARE(prompt(a)->body().contains(QStringLiteral("بعد الصلاة")), inside);
        QCOMPARE(prompt(a)->body().contains(QStringLiteral("بعد دقيقة تقريبًا")), !inside);
        key(a, Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
    }
    /// The whole card (the buttons and the key names under them included) stays inside the window at every text size the settings offer, at
    /// the two smallest sizes of the order, with each of the three texts.
    void theCardFitsAtEveryTextSize() {
        QTemporaryDir data;
        seedConfig(data.path());
        Sticks s;
        App a(full_.path(), data.path(), options(s));   // the bundled fonts, as on the wall
        QVERIFY(a.settled());
        const QVector<QPair<QString, QString>> texts = {
            {strings::usbUpdateTitle(text::ltrIsolate(QStringLiteral("10.20.30"))), strings::usbUpdateBody(false)},
            {strings::usbUpdateTitle(text::ltrIsolate(QStringLiteral("10.20.30"))), strings::usbUpdateBody(true)},
            {strings::usbResetTitle(), strings::usbResetBody()}};
        for (const QString& textSize : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            theme::ThemeController theme;
            theme.setTextSize(textSize);
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768)}) {
                for (const auto& t : texts) {
                    UsbPrompt p(&theme, t.first, t.second);
                    p.resize(size);
                    const QString what = textSize + QLatin1Char(' ') + QString::number(size.width());
                    QVERIFY2(p.rect().contains(p.cardRect()), qPrintable(what));
                    QVERIFY2(p.cardRect().contains(p.yesButton()) && p.cardRect().contains(p.noButton()), qPrintable(what));
                    QVERIFY2(p.yesButton().height() >= 44 && p.noButton().height() >= 44, qPrintable(what));   // large targets
                }
            }
        }
    }
    /// The place confirmation (rulings 193, 202) holds every idle close, the USB question's too: while it is open the question does not answer
    /// by itself, however long; once it goes, the question answers "no" at the manager's first retry (within a minute), not five minutes on.
    void thePlaceConfirmationHoldsTheQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QTest::qWait(100);
        // a stand-in under the confirmation's id: the integration's blocker looks at the id only
        QVERIFY(ov.open(new shell::Overlay(QString::fromLatin1(place_confirm::ids::kPlaceConfirm), shell::level::kModal, &a.win())));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        for (int i = 0; i < 3; ++i) {   // fifteen minutes and more with nobody at the keyboard
            *clock += UsbPrompt::kCloseAfterMs + ov.idlePolicy().retryMs;
            ov.idleCheck();
            QVERIFY(prompt(a));
            QVERIFY(spy.isEmpty());
        }
        ov.forceClose(QString::fromLatin1(place_confirm::ids::kPlaceConfirm));   // its 60 s expiry: no input
        QVERIFY(!ov.isOpen(QString::fromLatin1(place_confirm::ids::kPlaceConfirm)));
        *clock += ov.idlePolicy().retryMs - 1;   // the last blocked check asked again a minute after it
        ov.idleCheck();
        QVERIFY(prompt(a));
        QVERIFY(spy.isEmpty());
        *clock += 1;   // that retry: the question's own five minutes are long over
        ov.idleCheck();
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }
    /// A paired phone that proposes a location again and again (60 s on the wall, then 60 s suppressed, ruling 202) cannot keep the USB
    /// question: it answers "no" at most five minutes plus one retry after the last real input, even when the deadline falls inside a proposal.
    void aPhoneProposingAgainAndAgainDoesNotHoldTheQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        *clock += 20 * 1000;
        key(a, Qt::Key_A);   // the last real input
        const qint64 last = *clock;
        constexpr qint64 sec = 1000;
        const QString id = QString::fromLatin1(place_confirm::ids::kPlaceConfirm);
        // the proposals: from last + 30 s, 60 s open and 60 s closed, over and over; one of them covers last + 5 minutes
        const auto openAt = [&](qint64 t) {
            const qint64 r = t - (last + 30 * sec);
            return r >= 0 && r % (120 * sec) < 60 * sec;
        };
        const auto at = [&](qint64 t) {
            *clock = t;
            const bool want = openAt(t);
            if (want && !ov.isOpen(id)) ov.open(new shell::Overlay(id, shell::level::kModal, &a.win()));
            if (!want && ov.isOpen(id)) ov.forceClose(id);   // its expiry: no input
            ov.idleCheck();
        };
        const qint64 deadline = last + UsbPrompt::kCloseAfterMs;
        QVERIFY(openAt(deadline));
        int opened = 0;
        for (qint64 t = last + 10 * sec; t <= deadline; t += 10 * sec) {
            const bool wasOpen = ov.isOpen(id);
            at(t);
            if (!wasOpen && ov.isOpen(id)) ++opened;
            QVERIFY(prompt(a));
            QVERIFY(spy.isEmpty());
        }
        QVERIFY(opened >= 2);   // the question did see the phone's proposals come and go
        QVERIFY(ov.isOpen(id));   // held at its deadline
        for (qint64 t = deadline + 10 * sec; spy.isEmpty() && t <= deadline + ov.idlePolicy().retryMs; t += 10 * sec) at(t);
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }
    /// Ruling 435: Enter answers on its release, after a fresh press that came a second or more after the card appeared; auto-repeat never
    /// answers. An Enter held through the first question's answer therefore never answers the second one, and neither does a quick press
    /// in the second's first second. Esc stays immediate.
    void aHeldEnterDoesNotAnswerTheNextQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        auto send = [&](QEvent::Type type, bool autoRepeat) {
            QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &a.win();
            QKeyEvent e(type, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"), autoRepeat);
            QApplication::sendEvent(target, &e);
        };
        auto answers = std::make_shared<QList<bool>>();
        *s.roots << stick.path();
        // the first question: the PIN marker
        QTRY_VERIFY(prompt(a));
        QPointer<UsbPrompt> first = prompt(a);
        QVERIFY(first->title() == strings::usbResetTitle());
        connect(first.data(), &UsbPrompt::answered, this, [answers](bool yes) { answers->append(yes); });
        pastTheGuard(first);
        send(QEvent::KeyPress, false);   // the key goes down ...
        for (int i = 0; i < 5; ++i) {     // ... and is held: auto-repeat
            send(QEvent::KeyRelease, true);
            send(QEvent::KeyPress, true);
        }
        QCoreApplication::processEvents();
        QVERIFY(first);
        QVERIFY(answers->isEmpty());     // nothing until it is let go
        send(QEvent::KeyRelease, false);
        QCOMPARE(*answers, QList<bool>{true});
        QTRY_COMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        // the second question: the package. The same Enter pressed again at once, and held, then let go
        QTRY_VERIFY(prompt(a) && prompt(a)->title().contains(QStringLiteral("99.0.0")));
        QPointer<UsbPrompt> second = prompt(a);
        auto clock = std::make_shared<qint64>(0);
        second->setGuardClock([clock] { return *clock; });
        connect(second.data(), &UsbPrompt::answered, this, [answers](bool yes) { answers->append(yes); });
        for (int i = 0; i < 5; ++i) {   // auto-repeat of a key still down, past the guard as well
            send(QEvent::KeyPress, true);
            send(QEvent::KeyRelease, true);
            *clock += UsbPrompt::kClickGuardMs / 2;
        }
        send(QEvent::KeyRelease, false);   // let go: there was no fresh press for this card
        *clock = UsbPrompt::kClickGuardMs - 1;
        send(QEvent::KeyPress, false);     // a fresh press, but in the card's first second
        send(QEvent::KeyRelease, false);
        QCoreApplication::processEvents();
        QVERIFY(second);
        QCOMPARE(prompt(a), second.data());
        QCOMPARE(*answers, QList<bool>{true});
        key(a, Qt::Key_Escape);   // Esc: at once
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(*answers, (QList<bool>{true, false}));
        QVERIFY(a.integration->updates()->status().phase != settings::UpdateStatus::Phase::Ready);
    }
};

QTEST_MAIN(TestIntUsb)
#include "test_int_usb.moc"
