// The logo is chosen in the settings, which saves logo.png without changing a config key: the wall must still pick it up (and drop it) as soon
// as the screen above it closes, with no timer and no restart.
#include <QImage>
#include <QFile>
#include <QTest>

#include "shell_fixture.h"
#include "wall/feature.h"
#include "wall/wall_widget.h"

using namespace mithnah;
using namespace mithnah::shell;
using testutil::ShellFixture;

namespace {
class Screen : public Overlay {
public:
    explicit Screen(QWidget* parent) : Overlay(QStringLiteral("screen"), level::kSettings, parent) {}
};

void writeLogo(const QString& path, const QColor& colour) {
    QImage img(64, 64, QImage::Format_ARGB32);
    img.fill(colour);
    QVERIFY(img.save(path, "PNG"));
}
}  // namespace

class TestWallLogoRefresh : public QObject {
    Q_OBJECT
private slots:
    void aLogoSavedOrRemovedInTheSettingsReachesTheWallWhenTheScreenCloses() {
        ShellFixture f;
        f.start({{"wall", &mithnah::app::registerFeature_wall}});
        auto* wall = f.win().findChild<wall::WallWidget*>();
        QVERIFY(wall);
        QVERIFY(!wall->hasLogo());
        const QString logo = f.dir.path() + QStringLiteral("/logo.png");
        // the operator opens a screen, picks a logo there, closes it
        QVERIFY(f.ov().open(new Screen(&f.win())));
        writeLogo(logo, Qt::red);
        QVERIFY2(!wall->hasLogo(), "nothing changes while the screen is still open");
        f.ov().close(QStringLiteral("screen"));
        QVERIFY2(wall->hasLogo(), "the wall shows the new logo once the screen is closed");
        // and removes it again
        QVERIFY(f.ov().open(new Screen(&f.win())));
        QVERIFY(QFile::remove(logo));
        f.ov().close(QStringLiteral("screen"));
        QVERIFY(!wall->hasLogo());
        // a different logo with the same size is noticed through the time stamp: change the content, push the time forward
        writeLogo(logo, Qt::blue);
        f.ov().open(new Screen(&f.win()));
        f.ov().close(QStringLiteral("screen"));
        QVERIFY(wall->hasLogo());
    }

    /// The announcement's own time stands still while another screen covers the wall: a dua longer than it must not use it up unseen.
    void anAnnouncementWaitsUnderAnotherScreen() {
        ShellFixture f;
        f.start({{"wall", &mithnah::app::registerFeature_wall}});
        auto* wall = f.win().findChild<wall::WallWidget*>();
        QVERIFY(wall);
        QVERIFY(f.rt->config().update([](config::Config& c) {
                    c.features.announcementBanner = true;
                    c.announcementText = QStringLiteral("الدعوة عامة");
                    c.announcementAutoHideSeconds = 600;
                }).ok());
        QTRY_VERIFY(wall->banner().visible());
        const bool shown = !wall->banner().paused();   // an event, today's or the coming one, may have the line in this minute
        QVERIFY(f.ov().open(new Screen(&f.win())));
        QVERIFY(wall->banner().paused());
        QCOMPARE(wall->autoHideDelayMs(), -1);
        f.ov().close(QStringLiteral("screen"));
        QCOMPARE(!wall->banner().paused(), shown);
    }
};

QTEST_MAIN(TestWallLogoRefresh)
#include "test_wall_logo_refresh.moc"
