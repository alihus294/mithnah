// The composed application (AppRuntime + Integration + the real features) on the offscreen platform with the real content: healthy exactly
// once and never with a part of the content missing, quit, the shared time source, the restore warning on the wall, the legacy import.
#include <QtTest>

#include <QDirIterator>
#include <QTemporaryDir>

#include "fake_launcher.h"
#include "integration/integration.h"
#include "integration/strings_ar.h"
#include "library/library_service.h"
#include "settings/settings_overlay.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "wall/wall_widget.h"

namespace mithnah::app {
void registerFeature_library(shell::FeatureHost& host);
void registerFeature_onboarding(shell::FeatureHost& host);
void registerFeature_settings(shell::FeatureHost& host);
void registerFeature_slideshow(shell::FeatureHost& host);
void registerFeature_wall(shell::FeatureHost& host);
}  // namespace mithnah::app

using namespace mithnah;
using namespace mithnah::integration;

namespace {

constexpr std::int64_t kNow = 1797066000000LL;    // 2026-12-12 09:00 UTC
constexpr std::int64_t kBuild = 1796000000000LL;

void copyTree(const QString& from, const QString& to) {
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        const QString target = to + f.mid(from.size());
        QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath()));
        QVERIFY2(QFile::copy(f, target), qPrintable(target));
    }
}

QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void writeAll(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
    QCOMPARE(f.write(bytes), qint64(bytes.size()));
}

struct App {
    common::FakeClock clock{common::UtcMs{kNow}, 10800};
    std::shared_ptr<testutil::LauncherLog> launcher = std::make_shared<testutil::LauncherLog>();
    std::vector<int> exits;
    std::unique_ptr<Integration> integration;
    std::unique_ptr<shell::AppRuntime> rt;

    App(const QString& contentDir, const QString& dataDir) {
        qputenv("MITHNAH_CONTENT_DIR", contentDir.toLocal8Bit());   // the features resolve the folder themselves
        IntegrationOptions io;
        io.launcher = std::make_unique<testutil::FakeLauncher>(launcher);
        io.beatIntervalMs = 20;
        io.buildTime = common::UtcMs{kBuild};
        integration = std::make_unique<Integration>(std::move(io));
        shell::RuntimeOptions o;
        o.dataDir = dataDir;
        o.clock = &clock;
        o.secrets.pinIterations = 100;
        o.features = {{"library", &app::registerFeature_library}, {"onboarding", &app::registerFeature_onboarding}, {"settings", &app::registerFeature_settings},
                      {"slideshow", &app::registerFeature_slideshow}, {"wall", &app::registerFeature_wall}};
        integration->install(o);
        rt = std::make_unique<shell::AppRuntime>(std::move(o));
        rt->start();
        rt->window().setExitFunction([this](int code) { exits.push_back(code); });
        rt->window().showWall(false, QSize(1280, 720));
    }
    ~App() { rt.reset(); }
    shell::MainWindow& win() { return rt->window(); }
    bool settled() {
        auto* lib = library::LibraryService::find(&win());
        return QTest::qWaitFor([&] { return lib && lib->isLoaded() && !integration->health()->missing().contains(QStringLiteral("content_check")); }, 20000);
    }
    QString noticeText() { return integration->wallHost()->notice().text(); }
};

/// A saved config of a set-up mosque.
void seedConfig(const QString& dataDir) {
    storage::DurableFiles files(storage::platformFileOps());
    common::FakeClock clock{common::UtcMs{kNow - 86400000}, 10800};
    config::ConfigStore store(files, dataDir, clock);
    store.load();
    QVERIFY(store.update([](config::Config& c) {
        c.onboardingCompleted = true;
        c.mosqueName = QStringLiteral("مسجد النور");
    }).ok());
    QVERIFY(store.update([](config::Config& c) { c.clockFormat = QStringLiteral("24"); }).ok());
}

}  // namespace

class TestIntApp : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

private slots:
    void initTestCase() {
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), full_.path() + QStringLiteral("/data"));
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), full_.path() + QStringLiteral("/tz"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), full_.filePath(QStringLiteral("content.pack"))));
    }

    void healthyOnceWithEverythingInPlace() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QCOMPARE(a.launcher->healthy, 0);   // nothing is painted yet
        QCOMPARE(a.integration->health()->missing().first(), QStringLiteral("first_paint"));
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QVERIFY(a.integration->health()->missing().isEmpty());
        QVERIFY(a.launcher->beats > 0);
        QVERIFY(a.noticeText().isEmpty());
        QVERIFY(a.rt->config().update([](config::Config& c) { c.hideAsr = true; }).ok());
        QTest::qWait(100);
        QCOMPARE(a.launcher->healthy, 1);
    }

    void neverHealthyWithAPartMissing_data() {
        QTest::addColumn<QString>("part");
        QTest::addColumn<QString>("reason");
        QTest::newRow("content/data") << QStringLiteral("data") << QStringLiteral("regions.read_failed");
        for (const char* f : {"regions", "events", "cities", "marjas", "display-order", "aliases", "tasbih", "auto-content"})
            QTest::newRow(f) << QStringLiteral("data/%1.json").arg(QLatin1String(f)) << QStringLiteral("data.missing:%1.json").arg(QLatin1String(f));
        QTest::newRow("content/tz") << QStringLiteral("tz") << QStringLiteral("tz.zone_unreadable");
        QTest::newRow("content.pack") << QStringLiteral("content.pack") << QStringLiteral("content.pack_io");
    }
    void neverHealthyWithAPartMissing() {
        QFETCH(QString, part);
        QFETCH(QString, reason);
        QTemporaryDir content, data;
        copyTree(full_.path(), content.path());
        const QString victim = content.filePath(part);
        QVERIFY(QFileInfo(victim).isDir() ? QDir(victim).removeRecursively() : QFile::remove(victim));
        seedConfig(data.path());
        App a(content.path(), data.path());
        QVERIFY(a.settled());
        QTest::qWait(150);
        QCOMPARE(a.launcher->healthy, 0);
        QVERIFY2(a.integration->health()->missing().contains(reason), qPrintable(a.integration->health()->missing().join(' ')));
        QVERIFY(a.launcher->beats > 0);   // the wall itself runs on
        QCOMPARE(a.win().wall(), static_cast<QWidget*>(a.integration->wallHost()));
    }

    void aTruncatedDataFileIsNotHealthy() {
        QTemporaryDir content, data;
        copyTree(full_.path(), content.path());
        writeAll(content.filePath(QStringLiteral("data/cities.json")), readAll(content.filePath(QStringLiteral("data/cities.json"))).left(100000));
        App a(content.path(), data.path());
        QVERIFY(a.settled());
        QTest::qWait(100);
        QCOMPARE(a.launcher->healthy, 0);
    }

    // An update that cannot read the mosque's settings must roll back (the launcher then puts its snapshot of them back), not be confirmed.
    void aConfigThatHadToBeReplacedIsNotHealthy_data() {
        QTest::addColumn<bool>("backups");
        QTest::newRow("restored from a backup") << true;
        QTest::newRow("defaults") << false;
    }
    void aConfigThatHadToBeReplacedIsNotHealthy() {
        QFETCH(bool, backups);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        if (!backups) QVERIFY(QDir(data.filePath(QStringLiteral("backups"))).removeRecursively());
        {
            App a(full_.path(), data.path());
            QCOMPARE(a.rt->config().health(), backups ? config::ConfigHealth::RestoredFromBackup : config::ConfigHealth::Defaults);
            QVERIFY(a.settled());
            QTest::qWait(150);
            QCOMPARE(a.launcher->healthy, 0);
            QCOMPARE(a.integration->health()->missing(), QStringList{QStringLiteral("config")});
        }
        if (!backups) return;
        App next(full_.path(), data.path());   // the restored file is an ordinary, readable one now
        QTRY_VERIFY_WITH_TIMEOUT(next.launcher->healthy == 1, 20000);
    }

    void theOperatorsOwnBrokenFilesDoNotBlockHealthy() {
        QTemporaryDir data;
        seedConfig(data.path());
        for (const char* f : {"ui-prefs.json", "custom-content.json", "session.json", "time.json"}) writeAll(data.filePath(QLatin1String(f)), "ruined");
        App a(full_.path(), data.path());
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
    }

    void aFirstRunIsHealthyAndWritesNothing() {
        QTemporaryDir data;
        App a(full_.path(), data.path());
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QTest::qWait(200);
        QCOMPARE(QDir(data.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    void theInstallersQuitEventEndsTheAppWithZeroAndSavesTheTime() {
        QTemporaryDir data;
        seedConfig(data.path());
        {
            App a(full_.path(), data.path());
            QTRY_VERIFY(a.launcher->onQuit != nullptr);
            QVERIFY(a.rt->secrets().setPin(QStringLiteral("1234"), QString()).granted());   // a PIN must not be in the way
            a.launcher->onQuit();
            QCOMPARE(a.exits, std::vector<int>{0});
            QVERIFY(a.win().overlays()->top() == nullptr);
        }
        QVERIFY(QFile::exists(data.filePath(QStringLiteral("time.json"))));
        App next(full_.path(), data.path());
        QVERIFY(next.integration->timeHub()->store().lastSeen().has_value());
        QCOMPARE(next.integration->timeHub()->store().lastSeen()->ms, kNow);
    }

    void theWallAndEveryoneElseShareOneTimeSource() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        auto* controller = a.win().findChild<wall::WallController*>();
        QVERIFY(controller);
        time::TimeSource* source = a.integration->timeSource();
        QVERIFY(source);
        const QString before = controller->state().clockTime;
        const time::TimeProposal p = source->proposeFromPhone(common::UtcMs{kNow + 25 * 60000});
        QVERIFY(source->confirmProposal(p.id).ok());
        controller->tick();
        QVERIFY(controller->state().clockTime != before);
        QVERIFY(a.rt->config().update([](config::Config& c) { c.zone = QStringLiteral("Europe/London"); }).ok());
        QCOMPARE(a.integration->timeSource(), source);
        QCOMPARE(source->read().zoneOffsetSeconds, 0);   // the wall moved the shared source to the new zone
    }

    void aDeadClockBatteryStillGivesARunningHealthyWall() {
        QTemporaryDir data;
        seedConfig(data.path());
        { App a(full_.path(), data.path()); a.launcher->onQuit ? a.launcher->onQuit() : a.win().quitNow(0); }
        const QByteArray stamp = readAll(data.filePath(QStringLiteral("time.json")));
        QVERIFY(!stamp.isEmpty());
        App a(full_.path(), data.path());
        a.clock.setUtc(common::UtcMs{1230768000000LL});   // 2009
        auto* controller = a.win().findChild<wall::WallController*>();
        controller->tick();
        QCOMPARE(controller->state().timeWarning, wall::TimeWarning::ClockDate);
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        a.win().quitNow(0);
        QCOMPARE(readAll(data.filePath(QStringLiteral("time.json"))), stamp);
    }

    void aRestoredConfigWarnsOnTheWallUntilTheSettingsAreOpened_data() {
        QTest::addColumn<bool>("pin");
        QTest::newRow("without a PIN") << false;
        QTest::newRow("with a PIN") << true;
    }
    void aRestoredConfigWarnsOnTheWallUntilTheSettingsAreOpened() {
        QFETCH(bool, pin);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        { App a(full_.path(), data.path()); QCOMPARE(a.noticeText(), strings::restoreNotice()); }   // and the power goes
        App a(full_.path(), data.path());
        QCOMPARE(a.rt->config().health(), config::ConfigHealth::Normal);
        QTRY_COMPARE_WITH_TIMEOUT(a.noticeText(), strings::restoreNotice(), 20000);
        // visible, above the wall and not over it
        const NoticeLine& line = a.integration->wallHost()->notice();
        QWidget* wall = a.integration->wallHost()->wall();
        QVERIFY(line.isVisible());
        QVERIFY(line.height() >= 40);
        QCOMPARE(wall->geometry(), QRect(0, line.height(), 1280, 720 - line.height()));
        if (qEnvironmentVariableIsSet("MITHNAH_SHOT_DIR")) a.win().grab().save(qEnvironmentVariable("MITHNAH_SHOT_DIR") + QStringLiteral("/restore-notice.png"));
        if (pin) {
            QVERIFY(a.rt->secrets().setPin(QStringLiteral("1234"), QString()).granted());
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            a.win().overlays()->forceClose(QString::fromLatin1(shell::ids::kSettings));
            QCOMPARE(a.noticeText(), strings::restoreNotice());   // a passer-by without the PIN changed nothing
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            a.win().findChild<settings::SettingsOverlay*>()->submitGatePin(QStringLiteral("1234"));
            a.win().overlays()->forceClose(QString::fromLatin1(shell::ids::kSettings));
        } else {
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
        }
        QCOMPARE(a.noticeText(), QString());
        QCOMPARE(wall->geometry(), QRect(0, 0, 1280, 720));
        QVERIFY(!readAll(data.filePath(QStringLiteral("session.json"))).contains("restoreNotice"));
    }

    void theNoticeFitsOneLineOnEveryWall() {
        for (const QSize size : {QSize(1280, 720), QSize(1024, 768), QSize(1920, 1080)}) {
            QTemporaryDir data;
            App a(full_.path(), data.path());
            a.win().resize(size);
            a.integration->wallHost()->setNotice(strings::restoreNotice());
            const int h = a.integration->wallHost()->notice().height();
            // the painted size: 34 design px, at least 22
            const int px = std::max(22, qRound(34 * std::min(size.width() / 1920.0, size.height() / 1080.0)));
            const text::LaidText t = text::layoutText(strings::restoreNotice(), text::uiStyle(px), size.width() - 96);
            QCOMPARE(t.lineCount(), 1);
            QCOMPARE(t.stats().missing, 0);
            QVERIFY(t.height() <= h);
        }
        for (const QString& s : strings::all()) QCOMPARE(text::layoutText(s, text::uiStyle(30), 2000).stats().missing, 0);
    }

    void theOldAppsSettingsAreOnTheFirstFrame() {
        QTemporaryDir data;
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config/typical-v2.input.json"), data.filePath(QStringLiteral("prayer-config.json"))));
        App a(full_.path(), data.path());
        auto* controller = a.win().findChild<wall::WallController*>();
        QCOMPARE(controller->state().mosqueName, QStringLiteral("حسينية الإمام الحسن"));   // before any event loop ran
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QTRY_COMPARE(a.win().toasts()->currentKey(), QStringLiteral("legacy-import"));
        QVERIFY(!a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(!readAll(data.filePath(QStringLiteral("prayer-config.json"))).contains("settingsPinHash"));
    }

    void anIdleWallDoesNotRepaint() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QTest::qWait(300);
        struct Counter : QObject {
            int paints = 0;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type() == QEvent::Paint) ++paints;
                return false;
            }
        } counter;
        a.integration->wallHost()->installEventFilter(&counter);
        a.integration->wallHost()->wall()->installEventFilter(&counter);
        QTest::qWait(500);   // 25 heartbeats
        QCOMPARE(counter.paints, 0);
    }
};

QTEST_MAIN(TestIntApp)
#include "test_int_app.moc"
