// The wall feature takes the shared time source and the build time from the host once the integration has set them (work order U1, part 9),
// and keeps working with its own when nothing was set (today's behaviour).
#include <QTest>

#include <algorithm>

#include "common/clock.h"
#include "config/region_profile.h"
#include "shell/floating_menu.h"
#include "shell_fixture.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "wall/feature.h"
#include "wall/wall_widget.h"

using namespace mithnah;
using testutil::ShellFixture;

namespace {
time::TimeSource* g_shared = nullptr;
bool g_setBuildTime = false;
common::UtcMs g_buildTime{0};

void wallWithTheSharedTime(shell::FeatureHost& host) {
    if (g_shared) host.setTimeSource(g_shared);
    if (g_setBuildTime) host.setBuildTime(g_buildTime);
    mithnah::app::registerFeature_wall(host);
}
}  // namespace

class TestWallFeature : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { qputenv("MITHNAH_CONTENT_DIR", QByteArray(MITHNAH_CONTENT_DIR)); }
    void cleanup() {
        g_shared = nullptr;
        g_setBuildTime = false;
    }

    void theSharedTimeSourceIsTheOneTheWallDrives() {
        const common::FakeClock clock(common::UtcMs{1790000000000LL});
        // a zone that is NOT the build's default, so "the wall applied the configured zone" can be seen (the default comes from the region profile)
        const QString other = config::buildRegion().zone == QLatin1String("Asia/Riyadh") ? QStringLiteral("Asia/Baghdad") : QStringLiteral("Asia/Riyadh");
        auto riyadh = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), other);
        QVERIFY(riyadh.ok());
        time::MemoryTimeStore store;
        time::TimeSource shared(clock, std::move(riyadh.value()), common::UtcMs{1767225600000LL}, store);
        QCOMPARE(QString::fromStdString(shared.zone().name()), other);
        g_shared = &shared;
        ShellFixture f;
        f.start({{"wall", &wallWithTheSharedTime}});
        QVERIFY(f.win().findChild<wall::WallWidget*>());
        // the wall applied the configured zone (the region profile's) to the shared source instead of making one of its own
        QCOMPARE(QString::fromStdString(shared.zone().name()), f.rt->host().config.config().zone);
        QVERIFY(QString::fromStdString(shared.zone().name()) != other);
    }

    void withoutAnythingSetTheWallStillMakesItsOwn() {
        ShellFixture f;
        f.start({{"wall", &mithnah::app::registerFeature_wall}});
        QVERIFY(f.win().findChild<wall::WallWidget*>());
        QVERIFY(f.rt->host().timeSource() == nullptr);
        QCOMPARE(f.rt->host().buildTime().ms, 1767225600000LL);
    }

    void theBuildTimeSetOnTheHostIsKept() {
        g_setBuildTime = true;
        g_buildTime = common::UtcMs{1800000000000LL};
        ShellFixture f;
        f.start({{"wall", &wallWithTheSharedTime}});
        QVERIFY(f.win().findChild<wall::WallWidget*>());
        QCOMPARE(f.rt->host().buildTime().ms, 1800000000000LL);
    }

    /// Ruling 902: with nothing open the operator's window says what the wall says: the mosque and the next prayer, and «القائمة» stands there and not on the wall.
    void theOperatorsWindowSaysTheMosqueAndTheNextPrayer() {
        ShellFixture f;
        f.useTwoScreens();
        f.clock.setUtc(common::UtcMs{1790000000000LL});   // later than the build: the wall trusts it and shows the times
        f.start({{"wall", &mithnah::app::registerFeature_wall}});
        const auto* wallWidget = f.win().findChild<wall::WallWidget*>();
        QVERIFY(wallWidget);
        QCOMPARE(wallWidget->size(), QSize(1024, 768));
        QVERIFY(f.rt->config().update([](config::Config& c) { c.mosqueName = QStringLiteral("مسجد الاختبار"); }).ok());
        QCoreApplication::processEvents();
        QCOMPARE(f.desk()->shown().title, QStringLiteral("مسجد الاختبار"));
        const wall::WallState& s = wallWidget->controller()->state();
        QVERIFY(s.hasNext);
        QVERIFY(f.desk()->shown().headline.contains(s.nextName) && std::any_of(s.cells.begin(), s.cells.end(), [&f](const wall::PrayerCell& c) { return c.next && f.desk()->shown().headline.contains(c.wallTime); }));
        QVERIFY(f.desk()->shown().rows.isEmpty());
        QCOMPARE(f.win().menu()->window(), static_cast<QWidget*>(f.desk()));
        f.savePicture(f.desk(), "desk-wall");
        f.savePicture(&f.win(), "wall-wall");
        QTest::mouseClick(f.win().menu(), Qt::LeftButton);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kMenu)));
        f.savePicture(f.desk(), "desk-menu");
    }
};

QTEST_MAIN(TestWallFeature)
#include "test_wall_feature.moc"
