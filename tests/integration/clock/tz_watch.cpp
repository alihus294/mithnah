// Test tool (ruling 600), never shipped and never staged: a Qt process that is already running when Windows' time zone is changed with
// `tzutil /s`, and says what the app's own clock class sees. The CI step "Time zone change on the runner" (.github/workflows/ci.yml) starts it,
// changes the zone while it runs and judges the samples with tools/ci/check_tz_change.py.
//
// One line per sample:   S <monotonic ms> <utc ms> <os offset seconds>
//   monotonic ms        Clock::monotonicMs(), the process-wide steady clock (QElapsedTimer: the performance counter on Windows)
//   utc ms, offset      one systemClock().read(): the UTC instant and the OS offset taken from the SAME instant, as the app takes them
// It must stay ONE process across the change: the question is whether a running Qt process sees the new offset without a restart, so nothing
// is cached here and no zone is set from inside. QCoreApplication is constructed and its event loop is pumped every tick, as in the app (the
// Windows event dispatcher is what would receive a broadcast of the setting change).
//
//   tz_watch.exe --out FILE [--interval-ms N] [--max-seconds N]
//     --out          the samples go to FILE, flushed line by line (the CI step reads it while this program still runs); without it, to stdout
//     --interval-ms  time between samples (default 100)
//     --max-seconds  the program ends by itself after this long (default 60), so that it can never outlive a CI step that forgot it
// Exit 0 after --max-seconds, 2 for a bad argument or an output file that cannot be opened.
#include <QCoreApplication>
#include <QStringList>
#include <QThread>

#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "common/clock.h"

namespace {

bool parsePositive(const QString& text, int maxValue, int* out) {
    bool ok = false;
    const int v = text.toInt(&ok);
    if (!ok || v < 1 || v > maxValue) return false;
    *out = v;
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    QString outPath;
    int intervalMs = 100;
    int maxSeconds = 60;
    for (int i = 1; i < args.size(); ++i) {
        const QString& a = args.at(i);
        const bool hasValue = i + 1 < args.size();
        if (a == QLatin1String("--out") && hasValue) {
            outPath = args.at(++i);
        } else if (a == QLatin1String("--interval-ms") && hasValue && parsePositive(args.at(i + 1), 10000, &intervalMs)) {
            ++i;
        } else if (a == QLatin1String("--max-seconds") && hasValue && parsePositive(args.at(i + 1), 3600, &maxSeconds)) {
            ++i;
        } else {
            std::cerr << "tz_watch: bad argument " << a.toStdString() << "\n";
            return 2;
        }
    }

    std::ofstream file;
    if (!outPath.isEmpty()) {
        file.open(outPath.toStdString().c_str(), std::ios::out | std::ios::trunc);
        if (!file) {
            std::cerr << "tz_watch: cannot open " << outPath.toStdString() << "\n";
            return 2;
        }
    }
    std::ostream& out = outPath.isEmpty() ? static_cast<std::ostream&>(std::cout) : static_cast<std::ostream&>(file);

    const mithnah::common::Clock& sysClock = mithnah::common::systemClock();
    const std::int64_t endMs = sysClock.monotonicMs() + static_cast<std::int64_t>(maxSeconds) * 1000;
    for (;;) {
        // read() first, the monotonic reading right after it: the two are a few microseconds apart, far below the sample interval
        const mithnah::common::ClockReading r = sysClock.read();
        const std::int64_t mono = sysClock.monotonicMs();
        out << "S " << mono << ' ' << r.utc.ms << ' ' << r.osOffsetSeconds << std::endl;   // std::endl flushes: the reader polls the file
        if (mono >= endMs) break;
        QCoreApplication::processEvents();
        QThread::msleep(static_cast<unsigned long>(intervalMs));
    }
    return 0;
}
