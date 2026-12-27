// Screenshot goldens of the tracker screens (work order 4-3), offscreen, bundled fonts, a fixed clock and the real tasbih.json.
// Compared exactly only where the pixels are reproducible (the dev image: /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS.
// Windows pixels are NOT verified. MITHNAH_UPDATE_GOLDENS=1 rewrites the files.
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTest>

#include "library/library_wiring.h"
#include "shell_fixture.h"
#include "tracker/tracker_overlay.h"
#include "tracker/tracker_wiring.h"

using namespace mithnah;
using tracker::Prayer;
using testutil::ShellFixture;

namespace {
QString g_contentDir;
void wireLib(shell::FeatureHost& host) {
    library::ContentPaths p;
    p.dir = g_contentDir;
    library::wireLibrary(host, p);
}
void wireTrack(shell::FeatureHost& host) { tracker::wireTracker(host); }
bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
bool updateMode() { return qEnvironmentVariableIntValue("MITHNAH_UPDATE_GOLDENS") == 1; }
}  // namespace

class TestTrackerGolden : public QObject {
    Q_OBJECT
    ShellFixture f;
    QTemporaryDir contentDir;

    void start(QSize size = QSize(1280, 720)) {
        g_contentDir = contentDir.path();
        QDir().mkpath(g_contentDir + QStringLiteral("/data"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_SOURCE_ROOT "/content/data/tasbih.json"), g_contentDir + QStringLiteral("/data/tasbih.json")));
        f.start({{"library", &wireLib}, {"tracker", &wireTrack}});
        QVERIFY(f.rt->config().update([](config::Config& c) {
                    c.imamList = QStringList{QStringLiteral("الشيخ أحمد"), QStringLiteral("الشيخ علي")};
                    c.imamName = QStringLiteral("الشيخ أحمد");
                }).ok());
        if (size != QSize(1280, 720)) f.win().resize(size);
        f.key(Qt::Key_F5);
        QVERIFY(ov());
        // the pictures show the buttons: a click where none stands brings them
        QTest::mouseClick(ov(), Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QVERIFY(ov()->chromeVisible());
    }
    tracker::TrackerOverlay* ov() { return qobject_cast<tracker::TrackerOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kTracker))); }
    appstate::AppState& st() { return f.rt->state(); }

    void check(const QString& name, QSize size = QSize(1280, 720)) {
        QImage img = ov()->grab().toImage().convertToFormat(QImage::Format_RGB32);
        QCOMPARE(img.size(), size);
        const QString path = QStringLiteral(MITHNAH_TRACKER_GOLDEN_DIR "/") + name + QStringLiteral(".png");
        if (updateMode()) {
            QDir().mkpath(QStringLiteral(MITHNAH_TRACKER_GOLDEN_DIR));
            QVERIFY(img.save(path, "PNG"));
            return;
        }
        QImage want(path);
        QVERIFY2(!want.isNull(), qPrintable(QStringLiteral("golden missing: ") + path + QStringLiteral(" (MITHNAH_UPDATE_GOLDENS=1 creates it)")));
        want = want.convertToFormat(QImage::Format_RGB32);
        if (img != want) {
            const QString actual = QDir::temp().filePath(name + QStringLiteral(".actual.png"));
            img.save(actual, "PNG");
            QFAIL(qPrintable(QStringLiteral("pixels differ from %1 (actual written to %2)").arg(path, actual)));
        }
    }

private slots:
    void initTestCase() {
        if (!goldensEnabled() && !updateMode())
            QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
    }
    void init() {
        f.rt.reset();
        f.clock.setUtc(common::UtcMs{1760000000000LL});
        QDir(f.dir.path()).removeRecursively();
        QDir().mkpath(f.dir.path());
        QDir(contentDir.path()).removeRecursively();
        QDir().mkpath(contentDir.path());
    }

    void rakah() {
        start();
        st().trackerSelectPrayer(Prayer::Dhuhr);
        st().trackerNext();
        check(QStringLiteral("rakah-2-of-4-1280x720"));
    }
    void rakahOtherSizes() {
        for (const QSize size : {QSize(1366, 768), QSize(1920, 1080)}) {
            f.rt.reset();
            QDir(f.dir.path()).removeRecursively();
            QDir().mkpath(f.dir.path());
            QDir(contentDir.path()).removeRecursively();
            QDir().mkpath(contentDir.path());
            start(size);
            st().trackerSelectPrayer(Prayer::Dhuhr);
            st().trackerNext();
            check(QStringLiteral("rakah-2-of-4-%1x%2").arg(size.width()).arg(size.height()), size);
        }
    }
    void rakahChromeHidden() {
        start();
        st().trackerSelectPrayer(Prayer::Maghrib);
        ov()->chromeTimedOut();
        check(QStringLiteral("rakah-chrome-hidden-1280x720"));
    }
    void tasbih() {
        start();
        st().trackerSelectPrayer(Prayer::Fajr);
        st().trackerLast();
        check(QStringLiteral("tasbih-1280x720"));
    }
    void displayOnly() {
        start();
        st().trackerSelectPrayer(Prayer::Isha);
        st().trackerSetDisplayOnly(true);
        check(QStringLiteral("display-only-1280x720"));
    }
};

QTEST_MAIN(TestTrackerGolden)
#include "test_tracker_golden.moc"
