// The boxes of «ضبط التاريخ والوقت» without the screen: nothing is accepted untouched, nothing out of range is made into something else.
#include <QtTest>

#include <optional>
#include <string>

#include "settings/time_set_form.h"

using namespace mithnah;
using mithnah::settings::TimeSetForm;
using Box = mithnah::settings::TimeSetForm::Box;

namespace {
const common::CivilDate kDate{2027, 3, 15};
TimeSetForm form(bool h24 = false) { return TimeSetForm(h24, 2026, 2046, kDate); }
void type(TimeSetForm* f, Box b, const std::string& digits) {
    f->leave();
    for (const char c : digits) f->digit(b, c - '0');
}
int valueOf(const TimeSetForm& f, Box b) { return f.value(b).value_or(-1); }
}  // namespace

class TestTimeSetForm : public QObject {
    Q_OBJECT
private slots:
    void theTimeStartsEmptyAndTheDateOnlyFromABelievedOne() {
        TimeSetForm f = form();
        QCOMPARE(valueOf(f, Box::Day), 15);
        QCOMPARE(valueOf(f, Box::Month), 3);
        QCOMPARE(valueOf(f, Box::Year), 2027);
        for (const Box b : {Box::Hour, Box::Minute, Box::Meridiem}) QVERIFY(!f.value(b).has_value());
        QVERIFY(!f.result().has_value());
        type(&f, Box::Hour, "4");
        QVERIFY(!f.result().has_value());
        type(&f, Box::Minute, "35");
        QVERIFY(!f.result().has_value());   // صباحاً or مساءً is still missing
        f.step(Box::Meridiem, false);
        QVERIFY(f.result().has_value());
        QCOMPARE(f.result()->hour, 16);
        QCOMPARE(f.result()->minute, 35);
        TimeSetForm none(false, 2026, 2046, std::nullopt);
        TimeSetForm old(false, 2026, 2046, common::CivilDate{2010, 1, 1});
        for (const Box b : {Box::Day, Box::Month, Box::Year}) {
            QVERIFY(!none.value(b).has_value());
            QVERIFY(!old.value(b).has_value());
        }
    }
    void twelveIsMidnightInTheMorningAndNoonInTheEvening() {
        TimeSetForm f = form();
        type(&f, Box::Minute, "00");
        for (int h = 1; h <= 12; ++h) {
            type(&f, Box::Hour, std::to_string(h));
            f.step(Box::Meridiem, true);
            QCOMPARE(f.result()->hour, h == 12 ? 0 : h);
            f.step(Box::Meridiem, false);
            QCOMPARE(f.result()->hour, h == 12 ? 12 : h + 12);
        }
    }
    void aNumberOutOfRangeIsNoValueAndStaysAsTyped() {
        TimeSetForm f = form();
        f.step(Box::Meridiem, true);
        type(&f, Box::Hour, "7");
        type(&f, Box::Minute, "75");
        QVERIFY(!f.value(Box::Minute).has_value());
        QCOMPARE(f.typed(Box::Minute), std::string("75"));
        QVERIFY(!f.result().has_value());
        type(&f, Box::Minute, "5");
        QCOMPARE(valueOf(f, Box::Minute), 5);
        f.digit(Box::Minute, 9);
        QCOMPARE(valueOf(f, Box::Minute), 59);
        f.digit(Box::Minute, 3);   // after the last place a new number begins, and no digit goes to another box
        QCOMPARE(valueOf(f, Box::Minute), 3);
        QCOMPARE(valueOf(f, Box::Hour), 7);
        for (const char* h : {"0", "13", "00"}) {
            type(&f, Box::Hour, h);
            QVERIFY(!f.value(Box::Hour).has_value());
        }
        for (const char* y : {"2", "20", "202", "2025", "2047", "0027"}) {
            type(&f, Box::Year, y);
            QVERIFY(!f.value(Box::Year).has_value());
        }
        type(&f, Box::Year, "2028");
        QCOMPARE(valueOf(f, Box::Year), 2028);
    }
    void aDayTheMonthDoesNotHaveEmptiesTheDay() {
        TimeSetForm f = form();
        type(&f, Box::Day, "31");
        QCOMPARE(valueOf(f, Box::Day), 31);
        type(&f, Box::Month, "4");
        QVERIFY(!f.value(Box::Day).has_value());   // never 30, never 1 May
        type(&f, Box::Month, "2");
        type(&f, Box::Day, "29");
        QVERIFY(!f.value(Box::Day).has_value());   // 2027
        type(&f, Box::Year, "2028");
        type(&f, Box::Day, "29");
        QCOMPARE(valueOf(f, Box::Day), 29);
        f.step(Box::Year, true);
        QVERIFY(!f.value(Box::Day).has_value());
    }
    void aStepGoesRoundInItsOwnBoxOnly() {
        TimeSetForm f = form();
        f.step(Box::Minute, false);
        QCOMPARE(valueOf(f, Box::Minute), 59);
        type(&f, Box::Hour, "11");
        f.step(Box::Minute, true);
        QCOMPARE(valueOf(f, Box::Minute), 0);
        QCOMPARE(valueOf(f, Box::Hour), 11);
        f.step(Box::Meridiem, true);
        f.step(Box::Hour, true);
        f.step(Box::Hour, true);
        QCOMPARE(valueOf(f, Box::Hour), 1);
        QCOMPARE(valueOf(f, Box::Meridiem), TimeSetForm::kAm);
        type(&f, Box::Day, "31");
        f.step(Box::Day, true);
        QCOMPARE(valueOf(f, Box::Day), 1);
        QCOMPARE(valueOf(f, Box::Month), 3);
        type(&f, Box::Year, "2026");
        f.step(Box::Year, false);
        QCOMPARE(valueOf(f, Box::Year), 2026);
        type(&f, Box::Year, "2046");
        f.step(Box::Year, true);
        QCOMPARE(valueOf(f, Box::Year), 2046);
        f.clear(Box::Hour);
        QVERIFY(!f.value(Box::Hour).has_value());
        f.step(Box::Hour, true);
        QCOMPARE(valueOf(f, Box::Hour), 1);
    }
    void withTheTwentyFourHourClockThereIsNoMorningOrEvening() {
        TimeSetForm f = form(true);
        QVERIFY(!f.has(Box::Meridiem));
        type(&f, Box::Hour, "0");
        type(&f, Box::Minute, "7");
        QCOMPARE(f.result()->hour, 0);
        type(&f, Box::Hour, "23");
        QCOMPARE(f.result()->hour, 23);
        type(&f, Box::Hour, "24");
        QVERIFY(!f.result().has_value());
    }
};

QTEST_APPLESS_MAIN(TestTimeSetForm)
#include "test_time_set_form.moc"
