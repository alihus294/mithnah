// The four looks of the wall (ruling 887): the hour each one starts, the next change, and the part of the plate a window shows.
#include <QtTest>

#include "wall/wall_looks.h"

using namespace mithnah;
using wall::Look;

class TestWallLooks : public QObject {
    Q_OBJECT
private slots:
    void theHoursOfEachLook() {
        const std::optional<wall::LookTimes> times = wall::LookTimes{common::UtcMs{6 * kHour}, common::UtcMs{18 * kHour}};
        const auto at = [&](std::int64_t ms) { return wall::lookAt(common::UtcMs{ms}, times, theme::Occasion::Normal); };
        QVERIFY(at(0) == Look::Night);
        QVERIFY(at(6 * kHour - 1) == Look::Night);
        QVERIFY(at(6 * kHour) == Look::Day);
        QVERIFY(at(17 * kHour - 1) == Look::Day);
        QVERIFY(at(17 * kHour) == Look::Maghrib);
        QVERIFY(at(18 * kHour + 45 * kMinute - 1) == Look::Maghrib);
        QVERIFY(at(18 * kHour + 45 * kMinute) == Look::Night);
    }

    void aMartyrdomWinsAllDayAndTheOtherOccasionsChangeNothing() {
        const std::optional<wall::LookTimes> times = wall::LookTimes{common::UtcMs{6 * kHour}, common::UtcMs{18 * kHour}};
        for (int h = 0; h < 24; ++h) {
            const common::UtcMs now{h * kHour};
            QVERIFY(wall::lookAt(now, times, theme::Occasion::Shahadah) == Look::Mourning);
            QVERIFY(wall::lookAt(now, times, theme::Occasion::Wiladah) == wall::lookAt(now, times, theme::Occasion::Normal));
            QVERIFY(wall::lookAt(now, times, theme::Occasion::Eid) == wall::lookAt(now, times, theme::Occasion::Normal));
        }
        QVERIFY(!wall::nextLookChange(common::UtcMs{0}, times, theme::Occasion::Shahadah).has_value());
    }

    void withoutTimesItIsTheDayLook() {
        QVERIFY(wall::lookAt(common::UtcMs{0}, std::nullopt, theme::Occasion::Normal) == Look::Day);
        QVERIFY(wall::lookAt(common::UtcMs{0}, std::nullopt, theme::Occasion::Shahadah) == Look::Mourning);
        QVERIFY(!wall::nextLookChange(common::UtcMs{0}, std::nullopt, theme::Occasion::Normal).has_value());
    }

    // The next change is the first instant the look differs: the same before it, another at it.
    void theNextChangeIsTheInstantTheLookDiffers() {
        const std::optional<wall::LookTimes> times = wall::LookTimes{common::UtcMs{6 * kHour + 7}, common::UtcMs{18 * kHour + 11}};
        int changes = 0;
        common::UtcMs now{0};
        while (const auto next = wall::nextLookChange(now, times, theme::Occasion::Normal)) {
            QVERIFY(now < *next);
            QVERIFY(wall::lookAt(common::UtcMs{next->ms - 1}, times, theme::Occasion::Normal) == wall::lookAt(now, times, theme::Occasion::Normal));
            QVERIFY(wall::lookAt(*next, times, theme::Occasion::Normal) != wall::lookAt(now, times, theme::Occasion::Normal));
            now = *next;
            ++changes;
        }
        QCOMPARE(changes, 3);
    }

    void thePlateCoversEveryWindowUnstretched() {
        const QSize sizes[] = {QSize(1920, 1080), QSize(1366, 768), QSize(1280, 720), QSize(1280, 1024), QSize(1024, 768), QSize(3840, 2160), QSize(2560, 1080)};
        for (const QSize& window : sizes) {
            const QRectF source = wall::plateSource(window);
            QVERIFY(source.left() == 0);
            QVERIFY(source.top() >= -1e-6);
            QVERIFY(source.right() <= wall::kPlateWidth + 1e-6);
            QVERIFY(source.bottom() <= wall::kPlateHeight + 1e-6);
            const double sx = window.width() / source.width(), sy = window.height() / source.height();
            QVERIFY(qAbs(sx - sy) < 1e-6);
            QVERIFY(qAbs((wall::kPlateChannelY - source.top()) * sy - wall::channelY(window)) < 1e-6);   // the channel the layout reads is the one drawn
        }
        QVERIFY(qAbs(wall::channelY(QSize(1920, 1080)) - 500) < 1e-9);
    }

private:
    static constexpr std::int64_t kMinute = 60000;
    static constexpr std::int64_t kHour = 60 * kMinute;
};

QTEST_APPLESS_MAIN(TestWallLooks)
#include "test_wall_looks.moc"
