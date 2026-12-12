#include "shell/cli_options.h"

#include <QCommandLineOption>
#include <QCommandLineParser>

namespace mithnah::shell {

CliOptions parseCommandLine(const QStringList& arguments) {
    CliOptions o;
    QCommandLineParser cli;
    QCommandLineOption oShot(QStringLiteral("screenshot"), QStringLiteral("Save a PNG of the wall 0.5 s after the first paint."), QStringLiteral("png"));
    QCommandLineOption oExit(QStringLiteral("exit-after"), QStringLiteral("Quit cleanly after N seconds."), QStringLiteral("s"));
    QCommandLineOption oExitPaint(QStringLiteral("exit-after-first-paint"), QStringLiteral("Quit cleanly N seconds after the first paint."), QStringLiteral("s"));
    QCommandLineOption oTick(QStringLiteral("tick-log"), QStringLiteral("Write per-tick lateness (ms) CSV (+ .startup and .exit files)."), QStringLiteral("file"));
    QCommandLineOption oSize(QStringLiteral("size"), QStringLiteral("Frameless fixed-size window WxH instead of fullscreen."), QStringLiteral("WxH"));
    QCommandLineOption oData(QStringLiteral("data-dir"), QStringLiteral("Folder for config, secrets, session and logs."), QStringLiteral("dir"));
    cli.addOptions({oShot, oExit, oExitPaint, oTick, oSize, oData});
    if (!cli.parse(arguments)) {
        o.ok = false;
        o.error = cli.errorText();
        return o;
    }
    o.screenshot = cli.value(oShot);
    o.tickLog = cli.value(oTick);
    o.dataDir = cli.value(oData);
    auto seconds = [&](const QCommandLineOption& opt, double* out) {
        if (!cli.isSet(opt)) return true;
        bool good = false;
        const double v = cli.value(opt).toDouble(&good);
        if (!good || v < 0) {
            o.ok = false;
            o.error = QStringLiteral("bad value for --") + opt.names().first();
            return false;
        }
        *out = v;
        return true;
    };
    if (!seconds(oExit, &o.exitAfterSeconds) || !seconds(oExitPaint, &o.exitAfterPaintSeconds)) return o;
    if (cli.isSet(oSize)) {
        const QStringList wh = cli.value(oSize).split(QLatin1Char('x'));
        bool okW = false, okH = false;
        const int w = wh.value(0).toInt(&okW), h = wh.value(1).toInt(&okH);
        if (wh.size() != 2 || !okW || !okH || w < 320 || h < 240) {
            o.ok = false;
            o.error = QStringLiteral("bad --size");
            return o;
        }
        o.hasSize = true;
        o.size = QSize(w, h);
    }
    return o;
}

}  // namespace mithnah::shell
