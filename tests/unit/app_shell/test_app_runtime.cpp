// The application starts and paints (work order 4-1: "the app starts offscreen and paints"), in-process on the offscreen platform:
// startup order, first paint, the font load order, features plugged in through the table, config -> theme wiring, friendly load errors,
// the CI probe files, and idle quiet (no polling repaint).
#include <QImage>
#include <QSet>

#include "fonts/font_set.h"
#include "shell/cli_options.h"
#include "shell/error_presenter.h"
#include "shell/run_probe.h"
#include "shell/strings_ar.h"
#include "shell_fixture.h"

using namespace mithnah;
using namespace mithnah::shell;
using testutil::ShellFixture;

namespace {

int g_featureCalls = 0;
QString g_wallObjectName;

class TestWall : public QWidget {
public:
    explicit TestWall(QWidget* p) : QWidget(p) { setObjectName(QStringLiteral("test-wall")); }
};

class TestPanel : public Overlay {
public:
    explicit TestPanel(QWidget* p) : Overlay(QString::fromLatin1(ids::kSettings), level::kSettings, p) {}
    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
};

void registerTestFeature(FeatureHost& host) {
    ++g_featureCalls;
    host.setWallFactory([](QWidget* parent) -> QWidget* { return new TestWall(parent); });
    host.overlays().registerFactory(QString::fromLatin1(ids::kSettings), [](QWidget* p) -> Overlay* { return new TestPanel(p); });
}

int countDistinctColours(const QImage& img) {
    QSet<QRgb> seen;
    for (int y = 0; y < img.height(); y += 3)
        for (int x = 0; x < img.width(); x += 3) seen.insert(img.pixel(x, y));
    return seen.size();
}

}  // namespace

class TestAppRuntime : public QObject {
    Q_OBJECT
private slots:
    // first on purpose: the font state is per process
    void firstFramePaintsAndTheReadingFontLoadsAfterIt() {
        ShellFixture f;
        QVERIFY(!fonts::uiFontLoaded());
        QVERIFY(!fonts::readingFontLoaded());
        shell::RuntimeOptions o;
        o.dataDir = f.dir.path();
        o.osClock = &f.clock;
        f.rt = std::make_unique<shell::AppRuntime>(std::move(o));
        f.rt->start();
        QVERIFY2(fonts::uiFontLoaded(), "the UI font is loaded before the window is shown");
        QVERIFY2(!fonts::readingFontLoaded(), "the reading font waits for the first frame");
        QSignalSpy first(&f.win(), &MainWindow::firstPaint);
        f.win().showWall(false, QSize(1280, 720));
        QTRY_COMPARE_WITH_TIMEOUT(first.count(), 1, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(fonts::readingFontLoaded(), 2000);
        // really painted: a 1280x720 image with the gradient, the lattice, the card and the text
        QTest::qWait(100);
        const QImage img = f.win().grab().toImage();
        QCOMPARE(img.size(), QSize(1280, 720));
        QVERIFY2(countDistinctColours(img) > 60, "the first frame looks blank");
        QVERIFY(f.win().wall() != nullptr);
    }

    void fullscreenFramelessRtlWindow() {
        ShellFixture f;
        f.start();
        QVERIFY(f.win().windowFlags() & Qt::FramelessWindowHint);
        QCOMPARE(f.win().layoutDirection(), Qt::RightToLeft);
        QCOMPARE(f.win().windowTitle(), QStringLiteral("Mithnah"));
    }

    void idleWallDoesNotRepaintByItself() {
        ShellFixture f;
        f.clock.setUtc(common::UtcMs{1760000000000LL});   // second 20 of its minute: the next minute is 40 s away
        f.start();
        QTest::qWait(300);
        struct Counter : QObject {
            int n = 0;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type() == QEvent::Paint) ++n;
                return false;
            }
        } counter;
        qApp->installEventFilter(&counter);
        QTest::qWait(1500);
        qApp->removeEventFilter(&counter);
        QCOMPARE(counter.n, 0);
    }

    // Ruling 859 A(3): the clock the shipped app builds judges set clocks. RuntimeOptions without an osClock is what main() passes (only the
    // acceptance build's --test-clock-speed replaces it, with a clock that judges none); the time source reads host().osClock, the wall host().clock.
    // The test fixtures that turn it off are listed in docs/rebuild/phase8/M-J-PLAN.md.
    void theShippedAppsClockJudgesSetClocks() {
        QTemporaryDir dir;
        shell::RuntimeOptions o;
        QVERIFY(o.osClock == nullptr);
        o.dataDir = dir.path();
        o.secrets.pinIterations = 100;
        shell::AppRuntime rt(std::move(o));
        rt.start();
        QVERIFY(&rt.host().osClock == &common::systemClock());
        QVERIFY(rt.host().osClock.judgesJumps());
        QVERIFY(rt.host().clock.judgesJumps());
    }

    void featuresPlugIntoTheShellThroughTheTable() {
        g_featureCalls = 0;
        ShellFixture f;
        f.start({{"test", &registerTestFeature}});
        QCOMPARE(g_featureCalls, 1);
        QCOMPARE(f.win().wall()->objectName(), QStringLiteral("test-wall"));
        f.key(Qt::Key_F3);
        QCOMPARE(f.ov().openIds(), (QStringList{"settings"}));
        f.key(Qt::Key_Escape);
        QCOMPARE(f.ov().count(), 0);
    }

    // app/integration hangs on these two points (7-INT): a config saved in the first is what every later part sees
    void theIntegrationHooksRunInOrder() {
        ShellFixture f;
        QStringList order;
        shell::RuntimeOptions o;
        o.dataDir = f.dir.path();
        o.osClock = &f.clock;
        o.features = {{"test", &registerTestFeature}};
        g_featureCalls = 0;
        o.onConfigLoaded = [&](AppRuntime& rt) {
            order << QStringLiteral("config %1").arg(g_featureCalls);
            QVERIFY(rt.config().isFirstRun());
            QVERIFY(rt.config().update([](config::Config& c) { c.textSize = QStringLiteral("x-large"); }).ok());
        };
        o.onFeaturesReady = [&](FeatureHost& host) {
            order << QStringLiteral("features %1").arg(g_featureCalls);
            QVERIFY(host.wallFactory() != nullptr);
            host.setWallFactory([](QWidget* parent) -> QWidget* {
                auto* w = new TestWall(parent);
                w->setObjectName(QStringLiteral("replaced"));
                return w;
            });
        };
        f.rt = std::make_unique<shell::AppRuntime>(std::move(o));
        f.rt->start();
        QCOMPARE(order, (QStringList{QStringLiteral("config 0"), QStringLiteral("features 1")}));
        QCOMPARE(f.rt->theme().textScale(), theme::textScaleFactor(QStringLiteral("x-large")));
        QCOMPARE(f.win().wall()->objectName(), QStringLiteral("replaced"));
    }

    void aWallFeatureCanBeAbsent() {
        ShellFixture f;
        f.start();
        QVERIFY(f.win().wall() != nullptr);   // the placeholder
        f.key(Qt::Key_F3);                    // no settings feature: nothing opens, nothing breaks
        QCOMPARE(f.ov().count(), 0);
    }

    void configChangesReachTheTheme() {
        ShellFixture f;
        f.start();
        QCOMPARE(f.rt->theme().occasion(), theme::Occasion::Normal);
        auto r = f.rt->config().update([](config::Config& c) {
            c.occasionOverride = QStringLiteral("shahadah");
            c.textSize = QStringLiteral("x-large");
        });
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().code.c_str());
        QCOMPARE(f.rt->theme().occasion(), theme::Occasion::Shahadah);
        QCOMPARE(f.rt->theme().textScale(), 1.5);
        QVERIFY(f.rt->config().update([](config::Config& c) { c.occasionOverride = QStringLiteral("auto"); }).ok());
        QCOMPARE(f.rt->theme().occasion(), theme::Occasion::Normal);
    }

    void aCorruptConfigStartsWithDefaultsAndAFriendlyToast() {
        ShellFixture f;
        f.start({}, [](const QString& dir) {
            QFile file(dir + QStringLiteral("/config.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("{ not json at all");
        });
        QVERIFY2(f.win().toasts()->isShowing(), "a damaged config must be explained, not silent");
        const ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t);
        QCOMPARE(t->kind, ToastSpec::Kind::Error);
        QVERIFY(!t->title.isEmpty());
        QVERIFY(!t->footer.isEmpty());
        // and the app still runs with defaults
        QCOMPARE(f.rt->theme().textScale(), 1.25);
    }

    void aCleanStartWritesNothing() {
        ShellFixture f;
        f.start();
        QTest::qWait(200);
        QDir d(f.dir.path());
        QVERIFY2(d.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty(), qPrintable(d.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).join(',')));
    }

    // Every shell screen renders non-blank text; with MITHNAH_SHOT_DIR set the images are kept for a human to look at.
    void shellScreensRender() {
        ShellFixture f;
        f.start();
        f.win().resize(1920, 1080);
        QTest::qWait(100);
        const QString dir = qEnvironmentVariable("MITHNAH_SHOT_DIR");
        auto shot = [&](const char* name) {
            const QImage img = f.win().grab().toImage();
            QVERIFY2(countDistinctColours(img) > 40, name);
            if (!dir.isEmpty()) img.save(dir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
        };
        shot("wall");
        ToastSpec t = ErrorPresenter::specFor("storage.corrupt", -1, QString());
        f.win().toasts()->post(t);
        shot("wall-error-toast");
        f.win().toasts()->dismissCurrent();
        f.ov().open(QString::fromLatin1(ids::kMenu));
        shot("menu");
        f.ov().closeTop();
        f.win().requestQuit();
        shot("quit-confirm");
        f.ov().closeTop();
        QVERIFY(f.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.win().requestQuit();
        f.typeAscii(QStringLiteral("13"));
        shot("quit-pin");
        f.typeAscii(QStringLiteral("57"));
        f.key(Qt::Key_Return);
        shot("quit-pin-wrong");
    }

    /// D3 end to end: the support contact set through the real config shows in the footer of an error toast the runtime raises, and a runtime
    /// with none says where to write it (the call sites pass config.supportContact; there is no other source).
    void anErrorToastNamesTheSupportContactOfTheConfig() {
        ShellFixture f;
        f.start();
        auto& toasts = *f.win().toasts();
        f.win().errors()->show(std::string("security.pin_wrong"), f.rt->config().config().supportContact);   // a hint that names no one: the toast's line does
        QVERIFY(toasts.isShowing());
        QVERIFY(toasts.current()->footer.contains(strings::supportContactAskInstaller()));   // ruling 559: whom to call now (and nothing else, ruling 631)
        toasts.dismissCurrent();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.supportContact = QStringLiteral("0770123456"); }).ok());
        f.win().errors()->show(std::string("security.pin_wrong"), f.rt->config().config().supportContact);
        QVERIFY(toasts.isShowing());
        QVERIFY2(toasts.current()->footer.contains(strings::supportContactLine(QStringLiteral("0770123456"))), qPrintable(toasts.current()->footer));
        QVERIFY(!toasts.current()->footer.contains(strings::supportContactAskInstaller()));
        toasts.dismissCurrent();
        // the hint ends where the advice ends (ruling 838); the line that follows names whom to call and carries the number (ruling 651)
        f.win().errors()->show(std::string("storage.corrupt"), f.rt->config().config().supportContact);
        QVERIFY(toasts.isShowing());
        QVERIFY(toasts.current()->footer.contains(strings::supportContactLine(QStringLiteral("0770123456"))));
    }

    // ---- CLI and probe -----------------------------------------------------------------------------------------------------------

    void commandLine() {
        const CliOptions ok = parseCommandLine({"mithnah", "--size", "800x600", "--exit-after-first-paint", "3", "--tick-log", "t.csv",
                                                "--screenshot", "s.png", "--exit-after", "1.5", "--data-dir", "d"});
        QVERIFY2(ok.ok, qPrintable(ok.error));
        QCOMPARE(ok.size, QSize(800, 600));
        QVERIFY(ok.hasSize);
        QCOMPARE(ok.exitAfterPaintSeconds, 3.0);
        QCOMPARE(ok.exitAfterSeconds, 1.5);
        QCOMPARE(ok.tickLog, QStringLiteral("t.csv"));
        QCOMPARE(ok.dataDir, QStringLiteral("d"));
        QVERIFY(parseCommandLine({"mithnah"}).ok);
        QVERIFY(!parseCommandLine({"mithnah", "--size", "10x10"}).ok);
        QVERIFY(!parseCommandLine({"mithnah", "--size", "800"}).ok);
        QVERIFY(!parseCommandLine({"mithnah", "--exit-after", "soon"}).ok);
        QVERIFY(!parseCommandLine({"mithnah", "--nope"}).ok);
    }

    void dataDirResolution() {
        QCOMPARE(resolveDataDir(QStringLiteral("/x/y/../z")), QStringLiteral("/x/z"));
        qputenv("MITHNAH_DATA_DIR", "/from/env");
        QCOMPARE(resolveDataDir(QString()), QStringLiteral("/from/env"));
        QCOMPARE(resolveDataDir(QStringLiteral("/cli")), QStringLiteral("/cli"));
        qunsetenv("MITHNAH_DATA_DIR");
        QVERIFY(!resolveDataDir(QString()).isEmpty());
    }

    void probeWritesTheCiFiles() {
        ShellFixture f;
        shell::RuntimeOptions o;
        o.dataDir = f.dir.path();
        o.osClock = &f.clock;
        f.rt = std::make_unique<shell::AppRuntime>(std::move(o));
        f.rt->start();
        f.win().setExitFunction([](int) {});
        QTemporaryDir out;
        CliOptions cli;
        cli.tickLog = out.path() + QStringLiteral("/tick.csv");
        cli.screenshot = out.path() + QStringLiteral("/shot.png");
        QElapsedTimer proc;
        proc.start();
        ProbeContext ctx;
        ctx.process = &proc;
        ctx.shownMs = 5;
        RunProbe probe(&f.win(), cli, ctx);
        QVERIFY(probe.active());
        f.win().showWall(false, QSize(800, 600));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(cli.tickLog + QStringLiteral(".startup")), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(probe.tickCount() >= 2, 6000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(cli.screenshot), 5000);
        probe.writeExitStats();
        auto read = [](const QString& p) {
            QFile file(p);
            return file.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(file.readAll()) : QString();
        };
        const QString startup = read(cli.tickLog + QStringLiteral(".startup"));
        for (const char* key : {"first_paint_ms=", "shown_ms=5", "font_engine_request=none", "hinting=", "platform=offscreen", "version=", "git_rev="})
            QVERIFY2(startup.contains(QLatin1String(key)), qPrintable(startup));
        const QString exitFile = read(cli.tickLog + QStringLiteral(".exit"));
        for (const char* key : {"paints=", "paint_total_ms=", "ticks=", "max_late_ms=", "screenshot="})
            QVERIFY2(exitFile.contains(QLatin1String(key)), qPrintable(exitFile));
        const QString csv = read(cli.tickLog);
        QVERIFY(csv.startsWith(QLatin1String("seq,expected_ms,actual_ms,late_ms\n")));
        QImage shot(cli.screenshot);
        QCOMPARE(shot.size(), QSize(800, 600));
        QVERIFY(QFileInfo(cli.screenshot).size() > 10000);
    }
};

QTEST_MAIN(TestAppRuntime)
#include "test_app_runtime.moc"
