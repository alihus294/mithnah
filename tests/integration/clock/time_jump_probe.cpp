// Test tool (M-J plan, Phase 0), never shipped and never staged: the real TimeSource, over a memory store, while the ci job `clock-set` sets
// Windows' clock. Two walls in one process, as the app reads them: a plain one (nothing saved: it follows Windows) and a tied one (a phone's time
// one hour past Windows, confirmed at the start). tools/ci/check_clock_set.py reads what each showed across every set.
//
// One line per reading:  R <monotonic ms> <utc ms> <plain trust> <plain shown utc ms> <tied trust> <tied shown utc ms>
//   trust               T Trusted, Z Zone, D Doubt, U Unset (trustOf(), core/time/time_source.h)
// One line per set clock a wall judged (v2, M-J plan Phase 1):  J <monotonic ms> <plain|tied> <outcome> <step ms> <number>
//   outcome             Absorbed, AbsorbedAsked, Asked, NotAbsorbed or Logged (ClockJump::Outcome); the step as TimeSource::lastJump() gives it
//
//   time_jump_probe.exe --tz DIR --out FILE [--zone NAME] [--interval-ms N] [--max-seconds N]
//     --tz            the zone rules (content/tz of the checkout)
//     --zone          the mosque's zone (default Africa/Abidjan: +0 all year, as the runner's UTC zone)
// Exit 0 after --max-seconds, 2 for a bad argument, a zone that cannot be loaded or an output file that cannot be opened, 3 when the tied wall
// could not be confirmed.
#include <QCoreApplication>
#include <QStringList>
#include <QThread>

#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>

#include "common/clock.h"
#include "time/time_source.h"
#include "time/zone.h"

namespace {

using namespace mithnah;

bool parsePositive(const QString& text, int maxValue, int* out) {
    bool ok = false;
    const int v = text.toInt(&ok);
    if (!ok || v < 1 || v > maxValue) return false;
    *out = v;
    return true;
}

char letter(time::TimeTrust t) {
    switch (t) {
        case time::TimeTrust::Trusted: return 'T';
        case time::TimeTrust::Zone: return 'Z';
        case time::TimeTrust::Doubt: return 'D';
        case time::TimeTrust::Unset: return 'U';
    }
    return '?';
}

const char* outcomeName(time::ClockJump::Outcome o) {
    switch (o) {
        case time::ClockJump::Outcome::Absorbed: return "Absorbed";
        case time::ClockJump::Outcome::AbsorbedAsked: return "AbsorbedAsked";
        case time::ClockJump::Outcome::Asked: return "Asked";
        case time::ClockJump::Outcome::NotAbsorbed: return "NotAbsorbed";
        case time::ClockJump::Outcome::Logged: return "Logged";
    }
    return "?";
}

/// A J line for a judgement `source` has made since the last one printed.
void printJump(std::ostream& out, std::int64_t mono, const char* wall, const time::TimeSource& source, std::uint64_t* printed) {
    const std::optional<time::ClockJump>& j = source.lastJump();
    if (!j || j->number == *printed) return;
    *printed = j->number;
    out << "J " << mono << ' ' << wall << ' ' << outcomeName(j->outcome) << ' ' << j->stepMs << ' ' << j->number << std::endl;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    QString outPath, tzDir, zoneName = QStringLiteral("Africa/Abidjan");
    int intervalMs = 100;
    int maxSeconds = 60;
    for (int i = 1; i < args.size(); ++i) {
        const QString& a = args.at(i);
        const bool hasValue = i + 1 < args.size();
        if (a == QLatin1String("--out") && hasValue) {
            outPath = args.at(++i);
        } else if (a == QLatin1String("--tz") && hasValue) {
            tzDir = args.at(++i);
        } else if (a == QLatin1String("--zone") && hasValue) {
            zoneName = args.at(++i);
        } else if (a == QLatin1String("--interval-ms") && hasValue && parsePositive(args.at(i + 1), 10000, &intervalMs)) {
            ++i;
        } else if (a == QLatin1String("--max-seconds") && hasValue && parsePositive(args.at(i + 1), 3600, &maxSeconds)) {
            ++i;
        } else {
            std::cerr << "time_jump_probe: bad argument " << a.toStdString() << "\n";
            return 2;
        }
    }
    if (outPath.isEmpty() || tzDir.isEmpty()) {
        std::cerr << "time_jump_probe: --out and --tz are required\n";
        return 2;
    }
    common::Result<time::Zone> plainZone = time::loadZone(tzDir, zoneName);
    common::Result<time::Zone> tiedZone = time::loadZone(tzDir, zoneName);
    if (!plainZone.ok() || !tiedZone.ok()) {
        std::cerr << "time_jump_probe: cannot load zone " << zoneName.toStdString() << "\n";
        return 2;
    }
    std::ofstream out(outPath.toStdString().c_str(), std::ios::out | std::ios::trunc);
    if (!out) {
        std::cerr << "time_jump_probe: cannot open " << outPath.toStdString() << "\n";
        return 2;
    }

    const common::Clock& clock = common::systemClock();
    const common::UtcMs build{1577836800000LL};   // 2020-01-01: a runner's clock is after it
    time::MemoryTimeStore plainStore, tiedStore;
    time::TimeSource plain(clock, std::move(plainZone).value(), build, plainStore);
    time::TimeSource tied(clock, std::move(tiedZone).value(), build, tiedStore);
    if (!tied.confirmProposal(tied.proposeFromPhone(common::plusMs(clock.nowUtc(), common::kMsPerHour)).id).ok()) {
        std::cerr << "time_jump_probe: the tied wall could not be confirmed\n";
        return 3;
    }
    out << "# time_jump_probe v2" << std::endl;

    const std::int64_t endMs = clock.monotonicMs() + static_cast<std::int64_t>(maxSeconds) * 1000;
    std::uint64_t plainPrinted = 0, tiedPrinted = 0;
    for (;;) {
        const time::TimeReading p = plain.read();
        const time::TimeReading t = tied.read();
        const std::int64_t mono = clock.monotonicMs();
        out << "R " << mono << ' ' << clock.nowUtc().ms << ' ' << letter(time::trustOf(p.warnings)) << ' ' << p.utc.ms << ' '
            << letter(time::trustOf(t.warnings)) << ' ' << t.utc.ms << std::endl;
        printJump(out, mono, "plain", plain, &plainPrinted);
        printJump(out, mono, "tied", tied, &tiedPrinted);
        if (mono >= endMs) break;
        QCoreApplication::processEvents();
        QThread::msleep(static_cast<unsigned long>(intervalMs));
    }
    return 0;
}
