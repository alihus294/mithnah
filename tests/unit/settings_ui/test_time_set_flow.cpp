// The steps of «ضبط التاريخ والوقت»: nothing is saved but by «نعم، صحيحان» on a review of what core holds, after the guard.
#include <QtTest>

#include <optional>
#include <vector>

#include "settings/time_set_flow.h"

using namespace mithnah;
using mithnah::settings::TimeSetFlow;
using mithnah::settings::TimeSetForm;
using Item = TimeSetFlow::Item;
using Step = TimeSetFlow::Step;
using Note = TimeSetFlow::Note;

namespace {
struct Rig {
    std::int64_t now = 5000;
    time::WallRefusal refusal = time::WallRefusal::None;
    bool locked = false;
    common::Status result;
    std::optional<time::WallEntry> held;
    std::uint64_t lastId = 0;
    std::vector<common::CivilDateTime> begun;
    std::vector<std::uint64_t> saved;
    int cancels = 0;

    TimeSetFlow flow(bool h24 = false, std::optional<common::CivilDate> date = common::CivilDate{2027, 3, 15}) {
        TimeSetFlow::Port p;
        p.begin = [this](const common::CivilDateTime& t) -> std::optional<time::WallEntryAnswer> {
            if (locked) return std::nullopt;
            begun.push_back(t);
            time::WallEntryAnswer a;
            a.refusal = refusal;
            held.reset();
            if (!a.ok()) return a;
            a.entry.id = ++lastId;
            a.entry.wall = t;
            held = a.entry;
            return a;
        };
        p.held = [this] { return held; };
        p.save = [this](std::uint64_t id) {
            if (!held || held->id != id) return common::Status::failure("time.no_pending_proposal", "void");
            if (result.ok()) { saved.push_back(id); held.reset(); }
            return result;
        };
        p.cancel = [this] { ++cancels; held.reset(); };
        p.nowMs = [this] { return now; };
        TimeSetFlow f(TimeSetForm(h24, 2026, 2046, date), p);
        settle(&f);
        return f;
    }
    void settle(TimeSetFlow* f) { f->painted(); now += TimeSetFlow::kGuardMs; }
    // 9:05 صباحاً by keys alone, up to «التالي»
    void fill(TimeSetFlow* f) {
        while (f->focus() < Item::Hour) f->move(1);
        f->digit(9);
        f->move(1);
        f->digit(0);
        f->digit(5);
        f->move(1);
        f->vertical(true);
        f->move(1);
    }
    TimeSetFlow review() {
        TimeSetFlow f = flow();
        fill(&f);
        f.enter();
        settle(&f);
        return f;
    }
};
int n(Step s) { return static_cast<int>(s); }
int n(Item i) { return static_cast<int>(i); }
int n(Note i) { return static_cast<int>(i); }
}  // namespace

class TestTimeSetFlow : public QObject {
    Q_OBJECT
private slots:
    void byKeysAloneTheReviewOpensOnBackAndOnlyYesSaves() {
        Rig r;
        TimeSetFlow f = r.review();
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(n(f.focus()), n(Item::Back));
        QCOMPARE(static_cast<int>(r.begun.size()), 1);
        QCOMPARE(r.begun[0].hour, 9);
        QCOMPARE(r.begun[0].minute, 5);
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
        f.move(1);
        QCOMPARE(n(f.focus()), n(Item::Yes));
        f.enter();
        QCOMPARE(static_cast<int>(r.saved.size()), 1);
        QVERIFY(f.saved());
        QCOMPARE(n(f.step()), n(Step::Closed));
    }
    void byMouseAlone() {
        Rig r;
        TimeSetFlow f = r.flow();
        f.pressStep(TimeSetForm::Box::Hour, true);
        f.pressStep(TimeSetForm::Box::Minute, true);
        f.pressStep(TimeSetForm::Box::Meridiem, false);
        f.press(Item::Next);
        r.settle(&f);
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(r.begun[0].hour, 13);
        f.press(Item::Yes);
        QCOMPARE(static_cast<int>(r.saved.size()), 1);
    }
    void enterOnAFreshReviewGoesBackAndKeepsEveryBox() {
        Rig r;
        TimeSetFlow f = r.review();
        f.enter();
        QCOMPARE(n(f.step()), n(Step::Entry));
        QVERIFY(!r.held.has_value());
        QCOMPARE(f.form().value(TimeSetForm::Box::Day).value_or(-1), 15);
        QCOMPARE(f.form().value(TimeSetForm::Box::Hour).value_or(-1), 9);
        QCOMPARE(f.form().value(TimeSetForm::Box::Minute).value_or(-1), 5);
        QCOMPARE(f.form().value(TimeSetForm::Box::Meridiem).value_or(-1), int(TimeSetForm::kAm));
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
        r.settle(&f);
        f.press(Item::Next);   // the same boxes again are a new entry, read back again
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(n(f.focus()), n(Item::Back));
        QCOMPARE(static_cast<int>(r.lastId), 2);
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
    }
    void anEmptyBoxIsSaidAndGetsTheFocus() {
        Rig r;
        TimeSetFlow f = r.flow();
        f.press(Item::Next);
        QCOMPARE(n(f.note()), n(Note::EmptyBox));
        QCOMPARE(n(f.focus()), n(Item::Hour));
        QCOMPARE(static_cast<int>(r.begun.size()), 0);
        f.digit(9);
        QCOMPARE(n(f.note()), n(Note::None));   // the line goes as soon as it is acted on
        TimeSetFlow g = r.flow(false, std::nullopt);
        g.press(Item::Next);
        QCOMPARE(n(g.focus()), n(Item::Day));
    }
    void aDayTheMonthDoesNotHaveIsRefusedByNextWithTheDayInFocus() {
        Rig r;
        TimeSetFlow f = r.flow(false, common::CivilDate{2027, 2, 28});
        f.digit(3);
        f.digit(1);
        r.fill(&f);
        f.enter();
        QCOMPARE(n(f.step()), n(Step::Entry));
        QCOMPARE(n(f.note()), n(Note::NoSuchDate));
        QCOMPARE(n(f.focus()), n(Item::Day));
        QCOMPARE(f.form().value(TimeSetForm::Box::Day).value_or(-1), 31);
        QCOMPARE(static_cast<int>(r.begun.size()), 0);
        f.move(1);
        f.digit(3);   // March: the day he typed is still there
        while (f.focus() != Item::Next) f.move(1);
        f.enter();
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(r.begun[0].date.d, 31);
        QCOMPARE(r.begun[0].date.m, 3);
    }
    void whatCannotBeReadIsSaidWhenTheFocusLeavesIt() {
        struct Case { Item box; std::vector<int> digits; Note note; };
        const std::vector<Case> cases{{Item::Day, {3, 2}, Note::NoSuchDate},     {Item::Month, {1, 3}, Note::EmptyBox},
                                      {Item::Year, {2, 0, 2}, Note::EmptyBox},    {Item::Year, {1, 9, 9, 9}, Note::BeforeBuild},
                                      {Item::Hour, {2, 5}, Note::EmptyBox},       {Item::Minute, {7, 5}, Note::EmptyBox},
                                      {Item::Hour, {1, 5}, Note::None},           {Item::Year, {2, 7}, Note::None}};
        for (const Case& c : cases)
            for (const int how : {0, 1, 2, 3}) {
                Rig r;
                TimeSetFlow f = r.flow();
                f.press(c.box);
                for (const int d : c.digits) f.digit(d);
                QCOMPARE(n(f.note()), n(Note::None));   // while he types nothing is said
                if (how == 0) f.move(1);
                else if (how == 1) f.enter();
                else if (how == 2) f.press(c.box == Item::Day ? Item::Month : Item::Day);
                else f.pressStep(c.box == Item::Day ? TimeSetForm::Box::Month : TimeSetForm::Box::Day, true);
                QCOMPARE(n(f.note()), n(c.note));
            }
    }
    void nextWithTheMouseReadsTheBoxStillBeingTyped() {
        Rig r;
        TimeSetFlow f = r.flow();
        r.fill(&f);
        f.press(Item::Minute);
        f.digit(7);
        f.digit(5);
        f.press(Item::Next);
        QCOMPARE(n(f.note()), n(Note::EmptyBox));
        QCOMPARE(n(f.focus()), n(Item::Minute));
        f.digit(5);
        f.digit(5);
        f.press(Item::Year);
        f.digit(2);
        f.digit(8);
        f.press(Item::Next);
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(r.begun[0].date.y, 2028);
        QCOMPARE(r.begun[0].minute, 55);
    }
    void coresRefusalsStayOnTheBoxesWithTheirLine() {
        const struct { time::WallRefusal refusal; Note note; Item focus; } cases[] = {
            {time::WallRefusal::Invalid, Note::NoSuchDate, Item::Day},
            {time::WallRefusal::NoSuchTime, Note::NoSuchHour, Item::Hour},
            {time::WallRefusal::BeforeBuild, Note::BeforeBuild, Item::Day},
            {time::WallRefusal::OutOfRange, Note::NoSuchDate, Item::Day},
        };
        for (const auto& c : cases) {
            Rig r;
            r.refusal = c.refusal;
            TimeSetFlow f = r.review();
            QCOMPARE(n(f.step()), n(Step::Entry));
            QCOMPARE(n(f.note()), n(c.note));
            QCOMPARE(n(f.focus()), n(c.focus));
            QVERIFY(!f.entry().has_value());
        }
    }
    void everyStepIgnoresEnterAndPressesForASecondFromItsPaint() {
        Rig r;
        TimeSetFlow f = r.flow();
        r.fill(&f);
        f.enter();   // the review; not painted yet
        r.now += 60000;
        f.press(Item::Yes);
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
        f.painted();
        r.now += TimeSetFlow::kGuardMs - 1;
        f.painted();   // a repaint does not start it again
        f.press(Item::Yes);
        f.press(Item::Back);
        f.move(1);
        f.enter();
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
        r.now += 1;
        f.press(Item::Yes);   // the second half of a double click that began inside the guard (ruling 890)
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
        r.now += TimeSetFlow::kGuardMs;   // a whole second without a press
        f.press(Item::Yes);
        QCOMPARE(static_cast<int>(r.saved.size()), 1);
        TimeSetFlow g = r.review();
        g.press(Item::Back);
        g.press(Item::Next);                                   // the second half of a double click
        g.pressStep(TimeSetForm::Box::Hour, true);
        QCOMPARE(n(g.note()), n(Note::None));
        QCOMPARE(g.form().value(TimeSetForm::Box::Hour).value_or(-1), 9);
    }
    void aCardThatClosedAboveHoldsTheAnswersAndGoesBackToBack() {
        Rig r;
        TimeSetFlow f = r.review();
        f.move(1);
        f.hold();
        QCOMPARE(n(f.focus()), n(Item::Back));
        f.press(Item::Yes);
        QCOMPARE(static_cast<int>(r.saved.size()), 0);
        r.now += TimeSetFlow::kGuardMs;
        f.press(Item::Yes);
        QCOMPARE(static_cast<int>(r.saved.size()), 1);
    }
    void aVoidEntryGoesBackToTheBoxesAtTheTickOrTheAnswer() {
        for (const bool atTick : {true, false}) {
            Rig r;
            TimeSetFlow f = r.review();
            r.held.reset();   // the phone's time was confirmed, the PC slept, five minutes passed ...
            if (atTick) f.tick();
            else f.press(Item::Yes);
            QCOMPARE(n(f.step()), n(Step::Entry));
            QCOMPARE(n(f.note()), n(Note::Void));
            QVERIFY(!f.form().value(TimeSetForm::Box::Hour).has_value());
            QVERIFY(!f.form().value(TimeSetForm::Box::Minute).has_value());
            QVERIFY(!f.form().value(TimeSetForm::Box::Meridiem).has_value());
            QVERIFY(!f.takeError().has_value());
            QVERIFY(!f.saved());
        }
    }
    void theReviewShowsTheRunningTimeCoreHolds() {
        Rig r;
        TimeSetFlow f = r.review();
        r.held->wall.minute = 6;
        f.tick();
        QCOMPARE(f.entry()->wall.minute, 6);
    }
    void aFailedSaveChangesNothingAndTheReviewStaysOnBack() {
        Rig r;
        TimeSetFlow f = r.review();
        r.result = common::Status::failure("storage.write_failed", "disk");
        f.press(Item::Yes);
        QVERIFY(!f.saved());
        QCOMPARE(n(f.step()), n(Step::Review));
        QCOMPARE(n(f.focus()), n(Item::Back));
        const std::optional<common::Error> e = f.takeError();
        QVERIFY(e.has_value());
        QVERIFY(e->code == "storage.write_failed");
        QVERIFY(!f.takeError().has_value());
        QVERIFY(f.guarded());
    }
    void closingDropsTheEntryAndNothingAnswersAfterIt() {
        Rig r;
        TimeSetFlow f = r.review();
        f.close();
        QCOMPARE(r.cancels, 1);
        QVERIFY(!r.held.has_value());
        f.press(Item::Yes);
        f.enter();
        f.tick();
        QCOMPARE(n(f.step()), n(Step::Closed));
        QVERIFY(!f.saved());
        Rig l;
        TimeSetFlow g = l.flow();
        l.locked = true;
        l.fill(&g);
        g.enter();
        QCOMPARE(n(g.step()), n(Step::Closed));   // locked beneath it
    }
    void theSideArrowsChooseBetweenMorningAndEveningOnceAndThenMoveOn() {
        for (const bool left : {true, false}) {
            Rig r;
            TimeSetFlow f = r.flow();
            while (f.focus() != Item::Meridiem) f.horizontal(true);   // elsewhere they move
            QVERIFY(!f.form().value(TimeSetForm::Box::Meridiem));
            f.horizontal(left);
            QCOMPARE(n(f.focus()), n(Item::Meridiem));
            QCOMPARE(*f.form().value(TimeSetForm::Box::Meridiem), left ? TimeSetForm::kPm : TimeSetForm::kAm);
            f.horizontal(left);                                       // chosen: they move on and change nothing
            QCOMPARE(n(f.focus()), n(left ? Item::Next : Item::Minute));
            QCOMPARE(*f.form().value(TimeSetForm::Box::Meridiem), left ? TimeSetForm::kPm : TimeSetForm::kAm);
        }
    }
    void theBoxesOfA24HourWallHaveNoMeridiem() {
        Rig r;
        TimeSetFlow f = r.flow(true);
        while (f.focus() != Item::Minute) f.move(1);
        f.move(1);
        QCOMPARE(n(f.focus()), n(Item::Next));
        f.move(-1);
        QCOMPARE(n(f.focus()), n(Item::Minute));
        f.move(1);
        f.vertical(true);
        QCOMPARE(n(f.focus()), n(Item::Minute));
    }
};

QTEST_MAIN(TestTimeSetFlow)
#include "test_time_set_flow.moc"
