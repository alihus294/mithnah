// The power-cut sweep shared by the config power-cut tests: cut after every step of an operation, take every disk state the cut can leave,
// check each rebooted disk. Two programs, so that neither comes near the time limit of a test in the sanitizer build.
#pragma once

#include <QtTest>

#include "config_test_support.h"

namespace powercut {

using namespace mithnah;
using namespace mithnah::config;
using namespace configtest;
using storage::MemoryFileOps;


struct Tally {
    int cutPoints = 0;
    int states = 0;
    int violations = 0;
    QString first;
    void violation(const QString& what) {
        if (violations++ == 0) first = what;
    }
};

using Setup = std::function<void(MemoryFileOps&)>;
/// Runs the operation under test on `fs`; true when it reported success.
using Operation = std::function<bool(MemoryFileOps&)>;
/// Checks one rebooted disk; returns an empty string or the violation.
using Check = std::function<QString(MemoryFileOps&, bool reportedSuccess)>;

inline Tally run(const Setup& setup, const Operation& op, const Check& check) {
    Tally t;
    MemoryFileOps ref;
    setup(ref);
    ref.resetCounters();
    if (!op(ref)) {
        t.violation(QStringLiteral("reference run failed"));
        return t;
    }
    const int total = ref.steps();
    const QVector<MemoryFileOps::Op> ops = ref.log();
    for (const auto& s : ref.powerCutStates()) {
        ++t.states;
        const QString v = check(*s, true);
        if (!v.isEmpty()) t.violation(QStringLiteral("after a completed operation: ") + v);
    }
    for (int k = 0; k < total; ++k) {
        QVector<int> partials{0};
        if (ops[k] == MemoryFileOps::Op::Write) partials << 1 << 37 << 211 << (1 << 20);
        for (int partial : partials) {
            ++t.cutPoints;
            MemoryFileOps fs;
            setup(fs);
            fs.resetCounters();
            fs.failAfterSteps(k);
            fs.setPartialWriteBytes(partial);
            const bool ok = op(fs);
            for (const auto& s : fs.powerCutStates()) {
                ++t.states;
                const QString v = check(*s, ok);
                if (!v.isEmpty()) t.violation(QStringLiteral("cut after step %1 (partial %2): %3").arg(k).arg(partial).arg(v));
            }
        }
    }
    return t;
}

inline const QString kLastGoodPath = kConfig + QStringLiteral(".last-good");

inline const common::FakeClock& dayClock(int day) {
    static common::FakeClock clocks[3] = {common::FakeClock(common::UtcMs{kT0}, 3 * 3600),
                                          common::FakeClock(common::UtcMs{kT0 + common::kMsPerDay}, 3 * 3600),
                                          common::FakeClock(common::UtcMs{kT0 + 2 * common::kMsPerDay}, 3 * 3600)};
    return clocks[day];
}

inline const Config& oldConfig() {
    static const Config c = namedConfig(QStringLiteral("القديم"));
    return c;
}
inline const Config& newConfig() {
    static const Config c = [] {
        Config n = oldConfig();
        n.mosqueName = QStringLiteral("الجديد");
        n.adjustmentsMinutes[0] = 3;
        n.hijriCorrection = HijriCorrection{1448, 6, 1};
        return n;
    }();
    return c;
}

/// Reboot check of a config change: old or new, nothing else; reported success -> new; the store can save again.
inline QString checkOldOrNew(MemoryFileOps& disk, bool reportedSuccess, const Config& oldC, bool oldIsFirstRun, int day) {
    Rig rig(disk, dayClock(day));
    const LoadReport r = rig.store.load();
    const Config& got = rig.store.config();
    const bool isOld = oldIsFirstRun ? r.state == LoadState::FirstRun : (got == oldC);
    const bool isNew = got == newConfig() && r.state != LoadState::FirstRun;
    if (r.state == LoadState::Unavailable || r.state == LoadState::ResetToDefaults || r.state == LoadState::ReadOnlyNewerSchema)
        return QStringLiteral("load state %1 (%2)").arg(int(r.state)).arg(r.errorCode);
    if (!isOld && !isNew) return QStringLiteral("config is neither old nor new: mosque=%1").arg(got.mosqueName);
    if (reportedSuccess && !isNew) return QStringLiteral("a change reported saved was lost");
    if (!rig.store.update([](Config& c) { c.imamName = QStringLiteral("بعد الإقلاع"); }).ok())
        return QStringLiteral("cannot save after reboot");
    Rig again(disk, dayClock(day));
    again.store.load();
    if (again.store.config().imamName != QStringLiteral("بعد الإقلاع")) return QStringLiteral("save after reboot not durable");
    return QString();
}

inline void report(const char* name, const Tally& t) {
    qInfo("scenario=%s cut_points=%d states_checked=%d violations=%d", name, t.cutPoints, t.states, t.violations);
    if (t.violations) QFAIL(qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(name), t.first)));
    QVERIFY(t.cutPoints >= 5);
    QVERIFY(t.states > t.cutPoints);
}

}  // namespace powercut
