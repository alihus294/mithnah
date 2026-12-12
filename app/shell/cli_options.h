// The command line of the app. Flags marked (CI) are contracts with the CI scripts (tests/unit/app_smoke.cmake, tools/ci/footprint.ps1,
// coldstart-win.ps1, loadtrace.ps1); do not rename them. Parsing never shows a dialog (QCommandLineParser::parse, not process()).
#pragma once

#include <QSize>
#include <QString>
#include <QStringList>

namespace mithnah::shell {

struct CliOptions {
    bool ok = true;
    QString error;
    QString screenshot;          ///< (CI) --screenshot <png>: PNG of the window 0.5 s after the first paint
    QString tickLog;             ///< (CI) --tick-log <file>: per-second lateness CSV (+ .startup and .exit)
    double exitAfterSeconds = 0;       ///< (CI) --exit-after <s>
    double exitAfterPaintSeconds = 0;  ///< (CI) --exit-after-first-paint <s>
    bool hasSize = false;        ///< (CI) --size WxH: a frameless window of this size instead of fullscreen
    QSize size;
    QString dataDir;             ///< --data-dir <dir>; else MITHNAH_DATA_DIR; else the user's AppData folder
};

/// `arguments` is QCoreApplication::arguments() (program name first). Qt's own arguments (-platform) are already removed by QApplication.
CliOptions parseCommandLine(const QStringList& arguments);

}  // namespace mithnah::shell
