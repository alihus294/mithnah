// Mithnah wall: the composition root. Everything with behaviour lives in app/shell (window, overlays, keys, toasts, quit guard), app/theme,
// app/text and app/fonts; the feature modules (4-2 wall, 4-3 slideshow, 4-4 panels ...) register themselves through the generated feature
// table (app/CMakeLists.txt); app/integration connects them to the launcher, the disk and each other. This file only: cleans the
// environment, pins the font engine, parses the command line, builds the QApplication and the runtime, and turns the exit code into the
// process exit code (launcher contract: 0 clean, 2 bad command line, 70 fatal exception, 75 apply update, 76 restart).
// Public Qt API only (no private headers, Phase 2 ruling 6): whether the FreeType engine really runs is proven by the probe test
// tests/unit/font_engine_probe.cpp, which uses the same font_policy.h; the app only reports what it asked for.
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QTextStream>

#include <exception>
#include <vector>

#include "font_policy.h"
#ifdef MITHNAH_ACCEPTANCE_BUILD
#include "integration/acceptance_switches.h"
#endif
#include "integration/environment.h"
#include "integration/instance_guard.h"
#include "integration/integration.h"
#include "integration/read_only_file_ops.h"
#include "launcher/client/exit_codes.h"
#include "log/logger.h"
#include "mithnah/version.h"
#include "shell/app_runtime.h"
#include "shell/cli_options.h"
#include "shell/platform.h"
#include "shell/run_probe.h"

namespace mithnah::app {
const std::vector<mithnah::shell::FeatureEntry>& featureTable();   // generated: app/CMakeLists.txt
}

namespace {

using mithnah::launcher::kExitBadCommandLine;   // 2: a command line the app refuses (launcher/client/exit_codes.h)
using mithnah::launcher::kExitFatal;            // 70: an uncaught exception in main(): not 0 (clean), not 2, so the launcher can tell and restart

QElapsedTimer g_process;

}  // namespace

int runApp(int argc, char** argv) {
    g_process.start();
    // No crash dialogs, set before anything else can fail (Windows; no-op elsewhere).
    mithnah::shell::platform::applyProcessPolicy();

    // Foreign Qt settings and plugins, before anything reads them (ruling 2).
    const mithnah::integration::Environment environment = mithnah::integration::prepareEnvironment();

    // Pin the font engine BEFORE QApplication exists. Windows: FreeType, so glyph output is identical on Windows 7/10/11 and on
    // the Linux CI (Phase 0 decision 4). Skipped when the caller passed -platform itself (tests/offscreen) or when argv is a test run.
    // Linux uses FreeType through fontconfig by default. argv storage must outlive QApplication.
    std::vector<char> argStorage;
    bool pinned = false;
    std::vector<char*> args = mithnah::fontpolicy::pinnedArguments(argc, argv, &argStorage, &pinned);
    int qtArgc = int(args.size()) - 1;

    QApplication app(qtArgc, args.data());
    mithnah::integration::restrictLibraryPaths(environment);
    app.setApplicationName(QStringLiteral("Mithnah"));
    app.setOrganizationName(QString());   // data folder is <AppData>/Mithnah, not <AppData>/<org>/Mithnah
    app.setApplicationVersion(QLatin1String(mithnah::versionString()));
    app.setLayoutDirection(Qt::RightToLeft);
    mithnah::fontpolicy::applyHintingPolicy();

    // --test-hooks (ruling 128): command line only, never from the environment; the launcher never passes it. Taken out before the parser.
    QStringList arguments = app.arguments();
    const bool testHooks = arguments.removeAll(QStringLiteral("--test-hooks")) > 0;
#ifdef MITHNAH_ACCEPTANCE_BUILD
    // ruling 135: the acceptance build's four switches; the shipped build has none of this, so there they are unknown arguments
    mithnah::integration::acceptance::Switches acceptanceSwitches;
    {
        QString error;
        if (!mithnah::integration::acceptance::takeSwitches(arguments, &acceptanceSwitches, &error)) {
            QTextStream(stderr) << error << "\n";
            return kExitBadCommandLine;
        }
        if (acceptanceSwitches.any() && !testHooks) {
            QTextStream(stderr) << "the acceptance switches need --test-hooks\n";
            return kExitBadCommandLine;
        }
    }
#endif
    const mithnah::shell::CliOptions cli = mithnah::shell::parseCommandLine(arguments);
    if (!cli.ok) {
        QTextStream(stderr) << cli.error << "\n";
        return kExitBadCommandLine;
    }

    mithnah::shell::RuntimeOptions options;
    options.dataDir = mithnah::shell::resolveDataDir(cli.dataDir);
    options.features = mithnah::app::featureTable();
    options.keepDisplayOn = true;
    options.installQtMessageHandler = true;   // qWarning and above go to the log, nothing to a console nobody reads

    using Guard = mithnah::integration::InstanceGuard;
    auto launcher = mithnah::integration::systemLauncherSignals();
    Guard guard(mithnah::integration::systemInstanceChannel(options.dataDir));
    const Guard::Outcome outcome = guard.claim(launcher->underLauncher());
    if (outcome == Guard::Outcome::Leave) return 0;

    // Two walls on one data folder, and the other one cannot be made to go: this one shows the wall and changes nothing (ruling 82).
    mithnah::integration::ReadOnlyFileOps readOnly(mithnah::storage::platformFileOps());
    if (outcome == Guard::Outcome::Beside) options.fileOps = &readOnly;

    mithnah::integration::IntegrationOptions parts;
    parts.launcher = std::move(launcher);
    parts.besideAnotherWall = outcome == Guard::Outcome::Beside;
    parts.testHooks = testHooks;
#ifdef MITHNAH_ACCEPTANCE_BUILD
    {
        QString error;
        if (!mithnah::integration::acceptance::applySwitches(acceptanceSwitches, parts, options, &error)) {
            QTextStream(stderr) << error << "\n";
            return kExitBadCommandLine;
        }
    }
#endif
    mithnah::integration::Integration integration(std::move(parts));   // before the runtime: it must outlive the wall
    integration.install(options);
    mithnah::shell::AppRuntime runtime(options);
    runtime.start();
    if (outcome == Guard::Outcome::Beside) runtime.logger().warning(QStringLiteral("app"), QStringLiteral("another wall does not answer and cannot be ended: no phone remote, nothing is saved"));
#ifdef MITHNAH_ACCEPTANCE_BUILD
    runtime.logger().warning(QStringLiteral("app"), QStringLiteral("ACCEPTANCE BUILD (ruling 135): not for a mosque; acceptance switches %1")
                                                        .arg(acceptanceSwitches.any() ? QStringLiteral("on") : QStringLiteral("off")));
#endif
    if (testHooks) runtime.logger().warning(QStringLiteral("app"), QStringLiteral("test hooks on: pairing code file, missing install record taken as firewall ok"));
    if (outcome == Guard::Outcome::Replaced) runtime.logger().warning(QStringLiteral("app"), QStringLiteral("another wall did not answer: its process was ended"));
    if (!environment.removed.isEmpty())
        runtime.logger().info(QStringLiteral("app"), QStringLiteral("ignored environment: %1").arg(environment.removed.join(QLatin1Char(' '))));

    mithnah::shell::MainWindow& window = runtime.window();
    QObject::connect(&window, &mithnah::shell::MainWindow::frontRetaken, &window, [&runtime](const mithnah::shell::front::Report& report) {
        runtime.logger().warning(QStringLiteral("app"), QString::fromStdString(mithnah::shell::front::logLine(report) + " from=hidden"));
    });
    // WARNING because the log keeps nothing below it (CONVENTIONS section 5); not a fault.
    if (const auto front = window.showWall(!cli.hasSize, cli.size))
        runtime.logger().warning(QStringLiteral("app"), QString::fromStdString(mithnah::shell::front::logLine(*front)));

    guard.listen(
        &window,
        [&window] {
            if (window.isMinimized()) window.setWindowState(window.windowState() & ~Qt::WindowMinimized);
            window.raise();
            window.activateWindow();
        },
        [&window] { window.quitNow(0); });

    mithnah::shell::ProbeContext context;
    context.process = &g_process;
    context.shownMs = g_process.elapsed();
    if (pinned) context.fontEngineRequest = QStringLiteral("freetype");
    mithnah::shell::RunProbe probe(&window, cli, context);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &probe, [&probe] { probe.writeExitStats(); });

    return app.exec();
}

// The one outer edge (CONVENTIONS section 3): a standard-library exception (bad_alloc, length_error) that reaches main is a fatal
// resource/programming error. Log it and end with a distinct non-zero code so the launcher restarts the app. Qt itself never lets an
// exception out of a slot; our own code does not throw.
int main(int argc, char** argv) {
    try {
        return runApp(argc, argv);
    } catch (const std::exception& e) {
        qCritical("event=app.fatal kind=std_exception what=%s", e.what());
    } catch (...) {
        qCritical("event=app.fatal kind=unknown_exception");
    }
    return kExitFatal;
}
