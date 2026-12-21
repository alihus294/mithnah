// Test tool (M-J plan, Phase 0), never shipped and never staged: a Qt process that is already running when Windows' clock is set, and says what
// each of the clocks a jump detector could compare sees, and which messages a hidden top-level window receives. Modelled on tz_watch.cpp. The ci job
// `clock-set` (.github/workflows/ci.yml) starts it, sets the clock while it runs and judges the samples with tools/ci/check_clock_set.py.
//
// One line per sample:   S <monotonic ms> <ticks ms> <unbiased ms> <utc ms> <os offset seconds>
//   monotonic ms        Clock::monotonicMs(), the process-wide steady clock (QElapsedTimer: the performance counter on Windows)
//   ticks ms            GetTickCount64(): the time since Windows started, believed to count a sleep (M-J plan 2.2); elsewhere the monotonic clock
//   unbiased ms         QueryUnbiasedInterruptTime() / 10000: the same without the time asleep; elsewhere the monotonic clock
//   utc ms, offset      one systemClock().read(), as the app takes it
// One line per message:  M <monotonic ms> <utc ms> <name> <wParam>
//   name                POWERBROADCAST (wParam 4 suspend, 7 resume by a person, 18 automatic resume) or TIMECHANGE
// QCoreApplication is constructed and the window's messages are pumped every tick, as in the app (which gets them through Qt's own loop).
//
//   clock_watch.exe --out FILE [--interval-ms N] [--max-seconds N]      (the same arguments and exit codes as tz_watch.exe)
#include <QCoreApplication>
#include <QStringList>
#include <QThread>

#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "common/clock.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

bool parsePositive(const QString& text, int maxValue, int* out) {
    bool ok = false;
    const int v = text.toInt(&ok);
    if (!ok || v < 1 || v > maxValue) return false;
    *out = v;
    return true;
}

std::ostream* g_out = nullptr;

[[maybe_unused]] void message(const char* name, unsigned long long wParam) {
    const mithnah::common::Clock& c = mithnah::common::systemClock();
    *g_out << "M " << c.monotonicMs() << ' ' << c.read().utc.ms << ' ' << name << ' ' << wParam << std::endl;
}

#ifdef Q_OS_WIN
LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_POWERBROADCAST) {
        message("POWERBROADCAST", static_cast<unsigned long long>(wParam));
        return TRUE;
    }
    if (msg == WM_TIMECHANGE) message("TIMECHANGE", static_cast<unsigned long long>(wParam));
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/// A top-level window that is never shown: broadcasts reach top-level windows only (a message-only window gets none of them).
HWND makeWindow() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = &windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MithnahClockWatch";
    if (!RegisterClassW(&wc)) return nullptr;
    return CreateWindowExW(0, wc.lpszClassName, L"clock_watch", WS_OVERLAPPED, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
}

void pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

std::int64_t ticksMs() { return static_cast<std::int64_t>(GetTickCount64()); }
std::int64_t unbiasedMs() {
    ULONGLONG t = 0;
    return QueryUnbiasedInterruptTime(&t) ? static_cast<std::int64_t>(t / 10000) : -1;
}
#else
void pump() {}
std::int64_t ticksMs() { return mithnah::common::systemClock().monotonicMs(); }
std::int64_t unbiasedMs() { return mithnah::common::systemClock().monotonicMs(); }
#endif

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
            std::cerr << "clock_watch: bad argument " << a.toStdString() << "\n";
            return 2;
        }
    }

    std::ofstream file;
    if (!outPath.isEmpty()) {
        file.open(outPath.toStdString().c_str(), std::ios::out | std::ios::trunc);
        if (!file) {
            std::cerr << "clock_watch: cannot open " << outPath.toStdString() << "\n";
            return 2;
        }
    }
    std::ostream& out = outPath.isEmpty() ? static_cast<std::ostream&>(std::cout) : static_cast<std::ostream&>(file);
    g_out = &out;
    out << "# clock_watch v1" << std::endl;
#ifdef Q_OS_WIN
    if (!makeWindow()) out << "# no window: messages are not seen" << std::endl;
#endif

    const mithnah::common::Clock& sysClock = mithnah::common::systemClock();
    const std::int64_t endMs = sysClock.monotonicMs() + static_cast<std::int64_t>(maxSeconds) * 1000;
    for (;;) {
        const mithnah::common::ClockReading r = sysClock.read();
        const std::int64_t mono = sysClock.monotonicMs();
        out << "S " << mono << ' ' << ticksMs() << ' ' << unbiasedMs() << ' ' << r.utc.ms << ' ' << r.osOffsetSeconds << std::endl;
        if (mono >= endMs) break;
        pump();
        QCoreApplication::processEvents();
        QThread::msleep(static_cast<unsigned long>(intervalMs));
    }
    return 0;
}
