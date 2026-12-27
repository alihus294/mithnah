// «ضبط التاريخ والوقت» on the screen (1.0.6, E-1b), by the keys alone and by the mouse alone, through the unlocked settings. The steps without the screen are in
// test_time_set_flow. The guard of every step counts from its first paint, so a test paints (paint()) before it answers.
#include <QPointer>
#include <QTest>

#include "settings/strings_ar.h"
#include "settings/time_set_dialog.h"
#include "settings_fixture.h"
#include "shell/toast_host.h"
#include "storage/file_ops.h"
#include "time/time_source.h"
#include "time/zone.h"

#include "time_tab_support.h"

using testutil::SettingsFixture;
using Box = TimeSetForm::Box;
using Item = TimeSetFlow::Item;
using Step = TimeSetFlow::Step;
using Note = TimeSetFlow::Note;

namespace {
QString timeSetId() { return QString::fromLatin1(dialog_ids::kTimeSet); }
QString settingsId() { return QString::fromLatin1(shell::ids::kSettings); }
common::CivilDateTime in2027(int hour, int minute) { return common::CivilDateTime{{2027, 3, 15}, hour, minute, 0}; }
time::TimeReading doubt() { return readingOf(in2027(12, 0), kDoubtBits, time::TimeQuestion::Confirm); }
time::TimeReading trusted() { return readingOf(in2027(9, 5), 0, time::TimeQuestion::None); }

class PhoneBackend final : public TimeProposalBackend {
public:
    std::optional<TimeProposalInfo> current() const override { return info; }
    common::Status confirm(std::uint64_t) override { return common::Status(); }
    void decline(std::uint64_t) override { set(std::nullopt); }
    void set(const std::optional<TimeProposalInfo>& i) {
        info = i;
        emit changed();
    }
    std::optional<TimeProposalInfo> info;
};

void paint(TimeSetDialog* d) { d->grab(); }
void click(TimeSetDialog* d, const QRect& r) { QTest::mouseClick(d, Qt::LeftButton, Qt::NoModifier, r.center()); }
void click(TimeSetDialog* d, Item i) { click(d, d->itemRect(i)); }
int n(Step s) { return static_cast<int>(s); }
int n(Item i) { return static_cast<int>(i); }
int n(Note i) { return static_cast<int>(i); }
int boxValue(const TimeSetDialog* d, Box b) { return d->flow().form().value(b).value_or(-1); }

/// The set-time screen over the time tab on a reading by hand, painted; null when it did not open.
TimeSetDialog* openOn(SettingsFixture& f, FakePort* port) {
    SettingsOverlay* s = f.openSettings();
    if (!s) return nullptr;
    s->model()->setTimePort(port);
    s->setTab(Tab::Time);
    TimeSetDialog* d = s->openTimeSet();
    if (d) paint(d);
    return d;
}

/// 9:05 صباحاً by the keys alone, up to the focus on «التالي»; 15/3/2027 before it where the date boxes started empty (a time that is not trusted).
void typeTime(SettingsFixture& f, TimeSetDialog* d) {
    if (boxValue(d, Box::Day) == -1)
        for (const int key : {int(Qt::Key_1), int(Qt::Key_5), int(Qt::Key_Left), int(Qt::Key_3), int(Qt::Key_Left), int(Qt::Key_2), int(Qt::Key_0), int(Qt::Key_2), int(Qt::Key_7)}) f.key(key);
    for (int i = 0; i < 6 && d->flow().focus() != Item::Hour; ++i) f.key(Qt::Key_Left);
    f.key(Qt::Key_9);
    f.key(Qt::Key_Return);   // on to the minute
    f.key(Qt::Key_0);
    f.key(Qt::Key_5);
    f.key(Qt::Key_Left);
    f.key(Qt::Key_Up);       // صباحاً
    f.key(Qt::Key_Left);
}

/// To the review, painted.
void toReview(SettingsFixture& f, TimeSetDialog* d) {
    typeTime(f, d);
    f.key(Qt::Key_Return);
    paint(d);
}
}  // namespace

class TestTimeSetUi : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(loadTestFonts()); }

    void itOpensOnlyBehindThePin() {
        FakePort port;
        port.reading = doubt();
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->isLocked());
        s->model()->setTimePort(&port);
        QVERIFY(!s->openTimeSet());
        QVERIFY(!f.ov().isOpen(timeSetId()));
        s->submitGatePin(QStringLiteral("2468"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        QVERIFY(s->openTimeSet());
        QVERIFY(f.ov().isOpen(timeSetId()));
    }

    /// The button on the time tab: right under the answers where a time is needed, last where it is not. The tab opens on it
    /// only where the time is not set. One press opens the screen, and its second press does nothing there.
    void theButtonStandsWhereTheStateNeedsATime() {
        struct Case { const char* name; time::TimeReading reading; const char* above; const char* focus; };
        const Case cases[] = {
            {"unset", readingOf(in2027(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild), "time.clock", "time.set"},
            {"unset, Windows offered", readingOf(in2027(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild, in2027(13, 0)), "time.windows", "time.set"},
            {"doubt", doubt(), "time.confirm", "time.no"},
            {"doubt, two times", readingOf(in2027(12, 0), kDoubtBits, time::TimeQuestion::Confirm, in2027(13, 0)), "time.no", "time.no"},
            {"trusted", trusted(), "time.open", "time.confirm"},
            {"trusted, two times", readingOf(in2027(12, 0), 0, time::TimeQuestion::None, in2027(13, 0)), "time.open", "time.no"},
            {"zone alone", readingOf(in2027(12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None), "time.open", "time.open"},
        };
        for (const Case& c : cases) {
            FakePort port;
            port.reading = c.reading;
            SettingsFixture f;
            f.startSettings();
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->refreshClock();
            QStringList ids;
            for (const Row& r : s->currentRows()) ids << r.id;
            const int at = ids.indexOf(QStringLiteral("time.set"));
            QVERIFY2(s->focusedRowId() == QLatin1String(c.focus), qPrintable(QString::fromLatin1(c.name) + QStringLiteral(": ") + s->focusedRowId()));
            QVERIFY2(at > 0 && ids[at - 1] == QLatin1String(c.above), qPrintable(QString::fromLatin1(c.name) + QStringLiteral(": ") + ids.join(QLatin1Char(' '))));
            s->focusRow(QStringLiteral("time.set"));
            s->grab();
            f.guardRuns = true;
            f.guardNowMs += TimeSetFlow::kGuardMs;
            const QPoint p = s->rowRect(QStringLiteral("time.set")).center();
            QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, p);
            auto* d = qobject_cast<TimeSetDialog*>(f.ov().find(timeSetId()));
            QVERIFY2(d, c.name);
            paint(d);
            QTest::mouseDClick(d, Qt::LeftButton, Qt::NoModifier, p);
            QCOMPARE(n(d->flow().step()), n(Step::Entry));
            QCOMPARE(n(d->flow().focus()), n(Item::Day));
            for (const Box b : {Box::Hour, Box::Minute, Box::Meridiem}) QCOMPARE(boxValue(d, b), -1);
            QVERIFY(f.ov().isOpen(timeSetId()));
            QCOMPARE(port.acks + port.windows, 0);
        }
    }

    /// The time boxes always start empty; the date only from a time that is trusted. «التالي» on an empty box says so and goes to it.
    void emptyBoxesAreSaidAndTheFirstOneHasTheFocus() {
        for (const time::TimeTrust trust : {time::TimeTrust::Unset, time::TimeTrust::Doubt, time::TimeTrust::Zone, time::TimeTrust::Trusted}) {
            const bool filled = trust == time::TimeTrust::Trusted;
            FakePort port;
            // if and else, not a conditional between two readings: GCC 8 takes that for a use of an uninitialised value (time_tab_support.h, wallIf)
            if (trust == time::TimeTrust::Unset) port.reading = readingOf(in2027(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild);
            else if (trust == time::TimeTrust::Doubt) port.reading = doubt();
            else if (trust == time::TimeTrust::Zone) port.reading = readingOf(in2027(12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None);
            else port.reading = trusted();
            SettingsFixture f;
            f.startSettings();
            TimeSetDialog* d = openOn(f, &port);
            QVERIFY(d);
            QCOMPARE(n(d->flow().focus()), n(Item::Day));
            QCOMPARE(boxValue(d, Box::Day), filled ? 15 : -1);
            QCOMPARE(boxValue(d, Box::Month), filled ? 3 : -1);
            QCOMPARE(boxValue(d, Box::Year), filled ? 2027 : -1);
            for (const Box b : {Box::Hour, Box::Minute, Box::Meridiem}) QCOMPARE(boxValue(d, b), -1);
            click(d, Item::Next);
            QCOMPARE(n(d->flow().step()), n(Step::Entry));
            QCOMPARE(n(d->flow().note()), n(Note::EmptyBox));
            QCOMPARE(d->texts().note, str(Str::TimeSetEmpty));
            QCOMPARE(n(d->flow().focus()), n(filled ? Item::Hour : Item::Day));
            QCOMPARE(port.begins, 0);
        }
    }

    void aHeldSideArrowPassesTheMeridiemWithoutChoosing() {
        FakePort port;
        port.reading = doubt();
        SettingsFixture f;
        f.startSettings();
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        for (int i = 0; i < 6 && d->flow().focus() != Item::Meridiem; ++i) f.key(Qt::Key_Left);
        QCOMPARE(n(d->flow().focus()), n(Item::Meridiem));
        QCOMPARE(boxValue(d, Box::Meridiem), -1);
        QKeyEvent held(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier, QString(), true);
        d->handleKey(&held);
        QCOMPARE(n(d->flow().focus()), n(Item::Next));
        QCOMPARE(boxValue(d, Box::Meridiem), -1);
        f.key(Qt::Key_Right);
        f.key(Qt::Key_Left);   // pressed: it chooses the one on its side
        QCOMPARE(n(d->flow().focus()), n(Item::Meridiem));
        QCOMPARE(boxValue(d, Box::Meridiem), int(TimeSetForm::kPm));
    }

    void byTheKeysAloneInAnyScriptTheReviewOpensOnBackAndYesSaves() {
        for (const int zero : {0, 0x0660, 0x06F0}) {   // Latin digits; Arabic; a Persian or Urdu layout
            FakePort port;
            port.reading = doubt();
            port.afterAnswer = trusted();
            SettingsFixture f;
            f.startSettings();
            QPointer<TimeSetDialog> d = openOn(f, &port);
            QVERIFY(d);
            if (zero != 0) {
                const auto digit = [&f, zero](int v) { f.keyText(static_cast<Qt::Key>(Qt::Key_0 + v), QString(QChar(static_cast<ushort>(zero + v)))); };
                for (const int v : {1, 5}) digit(v);
                f.key(Qt::Key_Left);
                digit(3);
                f.key(Qt::Key_Left);
                for (const int v : {2, 0, 2, 7}) digit(v);
                f.key(Qt::Key_Left);
                digit(9);
                f.key(Qt::Key_Left);
                digit(0);
                digit(5);
                f.key(Qt::Key_Left);
                f.key(Qt::Key_Up);
                f.key(Qt::Key_Left);
            } else {
                typeTime(f, d);
            }
            QCOMPARE(boxValue(d, Box::Hour), 9);
            QCOMPARE(boxValue(d, Box::Minute), 5);
            QCOMPARE(boxValue(d, Box::Meridiem), int(TimeSetForm::kAm));
            QCOMPARE(n(d->flow().focus()), n(Item::Next));
            f.key(Qt::Key_Return);
            paint(d);
            QCOMPARE(n(d->flow().step()), n(Step::Review));
            QCOMPARE(n(d->flow().focus()), n(Item::Back));
            QVERIFY(d->texts().time.contains(QStringLiteral("٩:٠٥")));
            QVERIFY(d->texts().time.contains(str(Str::TimeSetAm)));
            QCOMPARE(d->texts().question, str(Str::TimeQuestionSuspect));
            QCOMPARE(port.saved.size(), 0);
            f.key(Qt::Key_Left);
            QCOMPARE(n(d->flow().focus()), n(Item::Yes));
            f.key(Qt::Key_Return);
            QCOMPARE(port.saved.size(), 1);
            QCOMPARE(port.saved.first().hour, 9);
            QCOMPARE(port.saved.first().minute, 5);
            QCOMPARE(port.saved.first().date.d, 15);
            QVERIFY(!f.ov().isOpen(timeSetId()));
            QVERIFY(f.ov().isOpen(settingsId()));
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCOMPARE(port.acks + port.windows, 0);
        }
    }

    /// The real clock behind it: the wall trusts the time after «نعم، صحيحان», and nothing before that changes it.
    void onlyYesMakesTheWallTrustTheTime() {
        common::Result<time::Zone> zone = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
        QVERIFY(zone.ok());
        common::CivilDateTime build;
        build.date = common::CivilDate{2026, 1, 1};   // the fixture's clock is in October 2025
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, zone.value(), common::utcMsFromUtcFields(build), store);
        f.rt->host().setTimeSource(&ts);
        QCOMPARE(int(time::trustOf(ts.read().warnings)), int(time::TimeTrust::Unset));
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->setTab(Tab::Time);
        TimeSetDialog* d = s->openTimeSet();
        QVERIFY(d);
        paint(d);
        for (const int key : {int(Qt::Key_1), int(Qt::Key_5), int(Qt::Key_Left), int(Qt::Key_3), int(Qt::Key_Left), int(Qt::Key_2), int(Qt::Key_0), int(Qt::Key_2), int(Qt::Key_7)}) f.key(key);
        toReview(f, d);
        QCOMPARE(n(d->flow().step()), n(Step::Review));
        QCOMPARE(int(time::trustOf(ts.read().warnings)), int(time::TimeTrust::Unset));   // shown, not saved
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QVERIFY(!f.ov().isOpen(timeSetId()));
        const time::TimeReading now = ts.read();
        QCOMPARE(int(time::trustOf(now.warnings)), int(time::TimeTrust::Trusted));
        QCOMPARE(now.wall.date.y, 2027);
        QCOMPARE(now.wall.date.m, 3);
        QCOMPARE(now.wall.date.d, 15);
        QCOMPARE(now.wall.hour, 9);
        QCOMPARE(now.wall.minute, 5);
        QVERIFY(s->model()->clockView());
        QCOMPARE(int(s->model()->clockView()->trust), int(time::TimeTrust::Trusted));
    }

    void escSavesNothingInEitherStep() {
        for (const bool review : {false, true}) {
            FakePort port;
            port.reading = doubt();
            SettingsFixture f;
            f.startSettings();
            TimeSetDialog* d = openOn(f, &port);
            QVERIFY(d);
            if (review) {
                toReview(f, d);
                QVERIFY(port.held.has_value());
            }
            f.key(Qt::Key_Escape);
            QVERIFY(!f.ov().isOpen(timeSetId()));
            QVERIFY(f.ov().isOpen(settingsId()));
            QVERIFY(!port.held.has_value());
            QCOMPARE(port.saved.size(), 0);
        }
    }

    void byTheMouseAloneFromEmptyBoxesToASavedTime() {
        FakePort port;
        port.reading = doubt();
        port.afterAnswer = trusted();
        SettingsFixture f;
        f.startSettings();
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        for (const Box b : {Box::Day, Box::Month, Box::Year, Box::Hour, Box::Minute}) QVERIFY(d->plusRect(b).right() < d->minusRect(b).left());   // as in the settings
        for (int i = 0; i < 31 && boxValue(d, Box::Day) != 15; ++i) click(d, d->plusRect(Box::Day));
        for (int i = 0; i < 12 && boxValue(d, Box::Month) != 3; ++i) click(d, d->plusRect(Box::Month));
        for (int i = 0; i < 20 && boxValue(d, Box::Year) != 2027; ++i) click(d, d->plusRect(Box::Year));
        for (int i = 0; i < 12 && boxValue(d, Box::Hour) != 9; ++i) click(d, d->plusRect(Box::Hour));
        for (int i = 0; i < 60 && boxValue(d, Box::Minute) != 58; ++i) click(d, d->minusRect(Box::Minute));
        click(d, d->minusRect(Box::Meridiem));   // مساءً
        QCOMPARE(boxValue(d, Box::Hour), 9);
        QCOMPARE(boxValue(d, Box::Minute), 58);
        QCOMPARE(boxValue(d, Box::Meridiem), int(TimeSetForm::kPm));
        click(d, Item::Next);
        paint(d);
        QCOMPARE(n(d->flow().step()), n(Step::Review));
        click(d, Item::Yes);
        QCOMPARE(port.saved.size(), 1);
        QCOMPARE(port.saved.first().date.d, 15);
        QCOMPARE(port.saved.first().date.m, 3);
        QCOMPARE(port.saved.first().date.y, 2027);
        QCOMPARE(port.saved.first().hour, 21);
        QCOMPARE(port.saved.first().minute, 58);
        QVERIFY(!f.ov().isOpen(timeSetId()));
    }

    /// «رجوع» keeps what he filled; a fresh opening does not.
    void backKeepsTheBoxesAndAFreshOpeningEmptiesTheTime() {
        FakePort port;
        port.reading = doubt();
        SettingsFixture f;
        f.startSettings();
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        toReview(f, d);
        f.key(Qt::Key_Return);   // «رجوع» has the focus
        paint(d);
        QCOMPARE(n(d->flow().step()), n(Step::Entry));
        QVERIFY(!port.held.has_value());
        QCOMPARE(boxValue(d, Box::Hour), 9);
        QCOMPARE(boxValue(d, Box::Minute), 5);
        QCOMPARE(boxValue(d, Box::Meridiem), int(TimeSetForm::kAm));
        click(d, Item::Back);
        QVERIFY(!f.ov().isOpen(timeSetId()));
        SettingsOverlay* s = qobject_cast<SettingsOverlay*>(f.ov().find(settingsId()));
        QVERIFY(s);
        d = s->openTimeSet();
        QVERIFY(d);
        for (const Box b : {Box::Hour, Box::Minute, Box::Meridiem}) QCOMPARE(boxValue(d, b), -1);
        QCOMPARE(port.saved.size(), 0);
    }

    /// Every step: what comes within a second of its first paint (the second press of a double click, a second Enter) does nothing.
    void theSecondPressOfADoubleClickDoesNothingOnAnyStep() {
        FakePort port;
        port.reading = doubt();
        port.afterAnswer = trusted();
        SettingsFixture f;
        f.startSettings();
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        typeTime(f, d);
        f.guardRuns = true;
        const auto pass = [&f] { f.guardNowMs += TimeSetFlow::kGuardMs; };
        const auto again = [&d](const QPoint& at) { QTest::mouseDClick(d, Qt::LeftButton, Qt::NoModifier, at); };
        pass();
        const QPoint next = d->itemRect(Item::Next).center();
        QTest::mouseClick(d, Qt::LeftButton, Qt::NoModifier, next);
        QCOMPARE(n(d->flow().step()), n(Step::Review));
        again(next);   // before the review was even painted
        paint(d);
        for (const Item i : {Item::Back, Item::Yes}) again(d->itemRect(i).center());
        f.key(Qt::Key_Return);
        QCOMPARE(n(d->flow().step()), n(Step::Review));
        QCOMPARE(port.saved.size(), 0);
        pass();
        const QPoint back = d->itemRect(Item::Back).center();
        QTest::mouseClick(d, Qt::LeftButton, Qt::NoModifier, back);
        QCOMPARE(n(d->flow().step()), n(Step::Entry));
        paint(d);
        again(back);
        for (const Item i : {Item::Back, Item::Next}) again(d->itemRect(i).center());
        again(d->plusRect(Box::Hour).center());
        QCOMPARE(n(d->flow().step()), n(Step::Entry));
        QVERIFY(f.ov().isOpen(timeSetId()));
        QCOMPARE(boxValue(d, Box::Hour), 9);
        pass();
        click(d, Item::Next);
        paint(d);
        pass();
        click(d, Item::Yes);
        QCOMPARE(port.saved.size(), 1);
        QVERIFY(!f.ov().isOpen(timeSetId()));
        // the second press now falls on the tab beneath: no button there confirms a time by it
        SettingsOverlay* s = qobject_cast<SettingsOverlay*>(f.ov().find(settingsId()));
        QVERIFY(s);
        s->grab();
        QVERIFY(rowNamed(s->currentRows(), "time.confirm"));
        QTest::mouseDClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks + port.windows, 0);
    }

    /// Ruling 890: a double click on «نعم» that begins just inside the guard saves nothing with its second press; «رجوع» waits no longer than before.
    void theSecondHalfOfARefusedYesSavesNoTime() {
        for (const bool back : {false, true}) {
            FakePort port;
            port.reading = doubt();
            port.afterAnswer = trusted();
            SettingsFixture f;
            f.startSettings();
            TimeSetDialog* d = openOn(f, &port);
            QVERIFY(d);
            typeTime(f, d);
            f.guardRuns = true;
            f.guardNowMs += TimeSetFlow::kGuardMs;
            click(d, Item::Next);
            QCOMPARE(n(d->flow().step()), n(Step::Review));
            paint(d);
            f.guardNowMs += TimeSetFlow::kGuardMs - 100;
            click(d, Item::Yes);
            f.guardNowMs += 200;
            click(d, back ? Item::Back : Item::Yes);
            QCOMPARE(port.saved.size(), 0);
            QCOMPARE(n(d->flow().step()), n(back ? Step::Entry : Step::Review));
            if (back) continue;
            f.guardNowMs += TimeSetFlow::kGuardMs;   // a whole second without a press
            click(d, Item::Yes);
            QCOMPARE(port.saved.size(), 1);
        }
    }

    void closingTheSettingsClosesItAndSavesNothing() {
        FakePort port;
        port.reading = doubt();
        SettingsFixture f;
        f.startSettings();
        QPointer<TimeSetDialog> d = openOn(f, &port);
        QVERIFY(d);
        toReview(f, d);
        f.ov().forceClose(settingsId());
        QVERIFY(!f.ov().isOpen(timeSetId()));
        QCOMPARE(port.saved.size(), 0);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!d);
    }

    /// A phone's question comes above the review; when it goes the review is held and back on «رجوع», and an entry that core dropped meanwhile is void.
    void aPhonesQuestionAboveTheReviewHoldsItAndAVoidEntryStartsTheTimeAgain() {
        FakePort port;
        port.reading = doubt();
        PhoneBackend phone;
        SettingsFixture f;
        f.startSettings();
        f.hub->setTimeProposalBackend(&phone);
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        toReview(f, d);
        f.key(Qt::Key_Left);
        QCOMPARE(n(d->flow().focus()), n(Item::Yes));
        f.guardRuns = true;
        f.guardNowMs += TimeSetFlow::kGuardMs;
        TimeProposalInfo info;
        info.id = 7;
        phone.set(info);
        const QString panel = QString::fromLatin1(dialog_ids::kTimeConfirm);
        QVERIFY(f.ov().isOpen(panel));
        QVERIFY(f.ov().isOpen(timeSetId()));
        QVERIFY(f.ov().top() != static_cast<shell::Overlay*>(d));
        phone.set(std::nullopt);
        QVERIFY(!f.ov().isOpen(panel));
        QCOMPARE(n(d->flow().focus()), n(Item::Back));
        click(d, Item::Yes);
        QCOMPARE(port.saved.size(), 0);
        port.held.reset();   // what core does when a phone's time is confirmed
        d->tick();
        QCOMPARE(n(d->flow().step()), n(Step::Entry));
        QCOMPARE(d->texts().note, str(Str::TimeSetVoid));
        QCOMPARE(boxValue(d, Box::Day), 15);
        for (const Box b : {Box::Hour, Box::Minute, Box::Meridiem}) QCOMPARE(boxValue(d, b), -1);
        QCOMPARE(port.saved.size(), 0);
    }

    void aFailedSaveIsSaidAndTheReviewStaysOnBack() {
        FakePort port;
        port.reading = doubt();
        SettingsFixture f;
        f.startSettings();
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        toReview(f, d);
        port.result = common::Status::failure(storage::kErrNoSpace, "no room");
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QCOMPARE(port.saved.size(), 0);
        QVERIFY(f.ov().isOpen(timeSetId()));
        QCOMPARE(n(d->flow().step()), n(Step::Review));
        QCOMPARE(n(d->flow().focus()), n(Item::Back));
        const shell::ToastSpec* said = f.win().toasts()->current();
        QVERIFY(said);
        QCOMPARE(said->title, QStringLiteral("مساحة القرص ممتلئة"));
        QVERIFY2(said->hint.contains(QStringLiteral("إعداداتك المحفوظة لم تتغيّر")), qPrintable(said->hint));
    }

    /// B2: the time tab was seen while the clock was not set, the time was set at the wall, and Windows is repaired later: one question at most.
    void windowsRepairedAfterTheTimeWasSetHereAsksOnce() {
        common::Result<time::Zone> zone = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
        QVERIFY(zone.ok());
        common::CivilDateTime build;
        build.date = common::CivilDate{2026, 1, 1};   // the fixture's clock is in October 2025
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, zone.value(), common::utcMsFromUtcFields(build), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->tab() == Tab::Time);   // seen: a manual set of Windows is expected
        TimeSetDialog* d = s->openTimeSet();
        QVERIFY(d);
        paint(d);
        toReview(f, d);
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QCOMPARE(int(ts.read().question), int(time::TimeQuestion::None));
        common::CivilDateTime repaired;
        repaired.date = common::CivilDate{2027, 3, 15};
        repaired.hour = 6;
        repaired.minute = 7;
        f.clock.setUtc(common::utcMsFromUtcFields(repaired));
        s->refreshClock();
        QVERIFY(s->model()->clockView());
        QCOMPARE(int(s->model()->clockView()->question), int(time::TimeQuestion::Confirm));
        s->activateRow(QStringLiteral("time.confirm"));
        QCOMPARE(int(ts.read().question), int(time::TimeQuestion::None));
        f.clock.advanceMs(3600000);
        s->refreshClock();
        QCOMPARE(int(s->model()->clockView()->question), int(time::TimeQuestion::None));
        QCOMPARE(int(s->model()->clockView()->trust), int(time::TimeTrust::Trusted));
    }

    /// B4: a phone's time is asked about over the wall itself, with the settings closed.
    void aPhonesTimeIsAskedAboutOverTheWall() {
        PhoneBackend phone;
        SettingsFixture f;
        f.startSettings();
        f.hub->setTimeProposalBackend(&phone);
        QVERIFY(!f.ov().isOpen(settingsId()));
        TimeProposalInfo info;
        info.id = 7;
        phone.set(info);
        const QString panel = QString::fromLatin1(dialog_ids::kTimeConfirm);
        QVERIFY(f.ov().isOpen(panel));
        QCOMPARE(f.ov().top(), f.ov().find(panel));
        QVERIFY(f.ov().find(panel)->isVisible());
        QVERIFY(!f.ov().isOpen(settingsId()));
        phone.set(std::nullopt);
        QVERIFY(!f.ov().isOpen(panel));
    }

    /// Everything is in the card, the card in the window, no target under 48 px and no target or line over another, with the longest refusal and both warnings.
    void everythingFitsAtEveryWindowAndTextSize_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("textSize");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* text : {"normal", "large", "x-large"})
                QTest::newRow(qPrintable(QStringLiteral("%1x%2 %3").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(text)))) << size << QString::fromLatin1(text);
    }
    void everythingFitsAtEveryWindowAndTextSize() {
        QFETCH(QSize, size);
        QFETCH(QString, textSize);
        FakePort port;
        port.reading = doubt();
        port.entryLike.olderThanLastSeen = true;
        port.entryLike.thisRunOnly = true;
        SettingsFixture f;
        f.startSettings();
        f.win().resize(size);
        f.rt->host().theme.setTextSize(textSize);
        TimeSetDialog* d = openOn(f, &port);
        QVERIFY(d);
        QCOMPARE(d->size(), size);
        const auto check = [d](const QVector<QRect>& targets, const QVector<QRect>& lines) {
            const QRect card = d->cardRect();
            if (!d->rect().contains(card)) return QStringLiteral("the card %1 px high leaves the window").arg(card.height());
            const QVector<QRect> all = targets + lines;
            for (int i = 0; i < all.size(); ++i) {
                if (all[i].isEmpty()) return QStringLiteral("place %1 is not there").arg(i);
                if (!card.contains(all[i])) return QStringLiteral("place %1 leaves the card").arg(i);
                if (i < targets.size() && (all[i].width() < 48 || all[i].height() < 48)) return QStringLiteral("target %1 is %2x%3").arg(i).arg(all[i].width()).arg(all[i].height());
                for (int j = 0; j < i; ++j)
                    if (all[i].intersects(all[j])) return QStringLiteral("places %1 and %2 meet").arg(j).arg(i);
            }
            return QString();
        };
        QVector<QRect> targets{d->itemRect(Item::Next), d->itemRect(Item::Back)};
        for (const Box b : {Box::Day, Box::Month, Box::Year, Box::Hour, Box::Minute, Box::Meridiem}) {
            targets << d->plusRect(b) << d->minusRect(b);
            if (b != Box::Meridiem) targets << d->itemRect(static_cast<Item>(b));
        }
        QString why = check(targets, {d->noteRect()});
        QVERIFY2(why.isEmpty(), qPrintable(why));
        const QRect next = d->itemRect(Item::Next);
        toReview(f, d);
        QCOMPARE(d->texts().older, str(Str::TimeSetOlder));
        QCOMPARE(d->texts().thisRun, str(Str::TimeSetThisRun));
        why = check({d->itemRect(Item::Back), d->itemRect(Item::Yes)}, {});
        QVERIFY2(why.isEmpty(), qPrintable(why));
        port.held.reset();
        d->tick();   // the longest line of the entry step; its room was kept, so no button has moved
        paint(d);
        QCOMPARE(d->texts().note, str(Str::TimeSetVoid));
        QCOMPARE(d->itemRect(Item::Next), next);
        const kit::Look look(&f.rt->host().theme, size);
        const QRect room = d->noteRect();
        const int needed = kit::blockHeight(str(Str::TimeSetVoid), kit::style(look, d->noteDesignPx(), look.pal.accentBrightText, Qt::AlignHCenter), room.width());
        QVERIFY2(needed <= room.height(), qPrintable(QStringLiteral("the line needs %1 px, its room is %2").arg(needed).arg(room.height())));
    }
};

QTEST_MAIN(TestTimeSetUi)
#include "test_time_set_ui.moc"
