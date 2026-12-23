// The wall feature takes the shared time source and the build time from the host once the integration has set them (work order U1, part 9),
// and keeps working with its own when nothing was set (today's behaviour).
#include <QTest>

#include "common/clock.h"
#include "config/region_profile.h"
#include "shell_fixture.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "wall/feature.h"
#include "wall/wall_strings.h"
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

    /// E Missed 3: with the clock not set and no phone paired, the wall's row sends nobody to a phone; pairing one changes the row at once, removing it back.
    void theUnsetRowNamesThePhoneOnlyWhenOneIsPaired() {
        g_setBuildTime = true;
        g_buildTime = common::UtcMs{4000000000000LL};   // later than any clock here: the time is certainly wrong
        ShellFixture f;
        f.start({{"wall", &wallWithTheSharedTime}});
        auto* w = f.win().findChild<wall::WallWidget*>();
        QVERIFY(w);
        // a place of its own: on the factory one the default-location row is drawn after the time's row, and the last warning painted would be that one
        QVERIFY(f.rt->host().config.update([](config::Config& c) { c.location.lat += 0.5; }).ok());
        QTRY_VERIFY(!w->controller()->state().defaultLocation);
        QVERIFY(w->controller()->state().timeWarning == wall::TimeWarning::ClockUnset);
        const auto row = [w] {
            w->grab();
            return w->painter().lastText(wall::TextRole::Warning);
        };
        QVERIFY(!w->painter().phonePaired());
        QCOMPARE(row(), wall::strings::clockUnsetWarningNoPhone());
        security::SecretsStore& secrets = f.rt->host().secrets;
        const auto added = secrets.addDevice(QStringLiteral("جوال"));
        QVERIFY(added.ok());
        QCOMPARE(row(), wall::strings::clockUnsetWarning());
        QVERIFY(secrets.revokeDevice(secrets.devices().first().id).ok());
        QCOMPARE(row(), wall::strings::clockUnsetWarningNoPhone());
    }

    void theBuildTimeSetOnTheHostIsKept() {
        g_setBuildTime = true;
        g_buildTime = common::UtcMs{1800000000000LL};
        ShellFixture f;
        f.start({{"wall", &wallWithTheSharedTime}});
        QVERIFY(f.win().findChild<wall::WallWidget*>());
        QCOMPARE(f.rt->host().buildTime().ms, 1800000000000LL);
    }
};

QTEST_MAIN(TestWallFeature)
#include "test_wall_feature.moc"
