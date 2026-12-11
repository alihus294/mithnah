// Work order 3-0, the central check: stop the durable write after EVERY step (and every cut write after a partial prefix), take
// EVERY disk state the power cut can leave (each directory's renames lost or kept, each unflushed file empty/torn/complete), reboot,
// and read: the result is always the complete old bytes or the complete new bytes. A successful write survives any later cut.
// The same harness run on a naive in-place writer must find torn reads, which proves it can see the failure it guards against.
#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <functional>
#include <memory>

#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::storage;

namespace {

const QString kDir = QStringLiteral("/data");
const QString kPath = QStringLiteral("/data/config.json");

Verdict jsonCheck(const QByteArray& b) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(b, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return Verdict::Corrupt;
    if (doc.object().value(QStringLiteral("future")).toBool()) return Verdict::KeepUntouched;
    return Verdict::Intact;
}

QByteArray doc(const char* v) { return QByteArray("{\"v\":\"") + v + "\"}"; }

using Setup = std::function<void(MemoryFileOps&)>;
using Writer = std::function<common::Status(MemoryFileOps&, const Validator&)>;

struct Tally {
    int cutPoints = 0;
    int states = 0;
    int violations = 0;
    QString first;
};

void violation(Tally& t, const QString& what) {
    if (t.violations++ == 0) t.first = what;
}

/// The bytes a reader sees, or "<not_found>" / "<error:code>".
QByteArray observe(MemoryFileOps& fs, const Validator& v) {
    DurableFiles df(fs);
    common::Result<DurableRead> r = df.readDurable(kPath, v);
    if (r) return r.value().bytes;
    if (r.error().code == kErrNotFound) return QByteArrayLiteral("<not_found>");
    return QByteArray("<error:") + r.error().code.c_str() + ">";
}

/// Runs `writer` cut after step k for every k (and every partial prefix when step k is a write) and checks every post-cut state.
Tally runHarness(const Setup& setup, const QByteArray& newBytes, const Validator& v, const Writer& writer) {
    Tally t;
    // What a reader sees before the write: the only legal "old" outcome.
    QByteArray before;
    {
        MemoryFileOps fs;
        setup(fs);
        fs.resetCounters();
        before = observe(fs, v);
    }
    // Reference run: number of steps, which of them are writes, and durability of a completed write.
    MemoryFileOps ref;
    setup(ref);
    ref.resetCounters();
    if (!writer(ref, v)) {
        violation(t, QStringLiteral("reference write failed"));
        return t;
    }
    const int total = ref.steps();
    const QVector<MemoryFileOps::Op> ops = ref.log();
    for (const auto& s : ref.powerCutStates()) {
        ++t.states;
        const QByteArray seen = observe(*s, v);
        if (seen != newBytes)
            violation(t, QStringLiteral("completed write lost after power cut: saw %1").arg(QString::fromUtf8(seen)));
    }

    for (int k = 0; k < total; ++k) {
        QVector<int> partials{0};
        if (ops[k] == MemoryFileOps::Op::Write)
            for (int p = 1; p < newBytes.size(); ++p) partials.append(p);  // every partial prefix of the cut write
        for (int partial : partials) {
            ++t.cutPoints;
            MemoryFileOps fs;
            setup(fs);
            fs.resetCounters();
            fs.failAfterSteps(k);
            fs.setPartialWriteBytes(partial);
            if (writer(fs, v)) violation(t, QStringLiteral("write reported success although cut at step %1").arg(k));
            for (const auto& s : fs.powerCutStates()) {
                ++t.states;
                const QByteArray seen = observe(*s, v);
                if (seen != before && seen != newBytes) {
                    violation(t, QStringLiteral("cut after step %1 (partial %2): reader saw %3, expected %4 or %5")
                                     .arg(k)
                                     .arg(partial)
                                     .arg(QString::fromUtf8(seen), QString::fromUtf8(before), QString::fromUtf8(newBytes)));
                    continue;
                }
                // The rebooted machine must also be able to save again and read that back (leftover temp files are harmless).
                DurableFiles df(*s);
                const QByteArray next = doc("after-reboot");
                if (!df.writeDurable(kPath, next, v) || observe(*s, v) != next)
                    violation(t, QStringLiteral("cut after step %1: could not save after reboot").arg(k));
            }
        }
    }
    return t;
}

common::Status durableWrite(MemoryFileOps& fs, const Validator& v, const QByteArray& bytes) {
    DurableFiles df(fs);
    return df.writeDurable(kPath, bytes, v);
}

}  // namespace

class TestStoragePowerCut : public QObject {
    Q_OBJECT
private:
    void check(const char* name, const Setup& setup, const Validator& v) {
        const QByteArray next = doc("new-value");
        const Tally t = runHarness(setup, next, v, [&](MemoryFileOps& fs, const Validator& val) {
            return durableWrite(fs, val, next);
        });
        qInfo("scenario=%s validator=%s cut_points=%d states_checked=%d violations=%d", name, v ? "json" : "none", t.cutPoints,
              t.states, t.violations);
        if (t.violations) QFAIL(qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(name), t.first)));
        QVERIFY(t.cutPoints >= 5);
        QVERIFY(t.states > t.cutPoints);
    }

    void allValidators(const char* name, const Setup& setup) {
        check(name, setup, Validator(jsonCheck));
        if (QTest::currentTestFailed()) return;
        check(name, setup, Validator());
    }

private slots:
    void firstWrite() {
        allValidators("first-write", [](MemoryFileOps&) {});
    }

    void replaceIntactMain() {
        allValidators("main-only", [](MemoryFileOps& fs) { fs.putDurable(kPath, doc("old")); });
    }

    void replaceWithExistingLastGood() {
        allValidators("main-and-last-good", [](MemoryFileOps& fs) {
            fs.putDurable(kPath, doc("old"));
            fs.putDurable(DurableFiles::lastGoodPath(kPath), doc("older"));
        });
    }

    void replaceCorruptMainKeepsLastGood() {
        // The reader sees last-good before; after any cut it sees last-good or new, never the torn main.
        allValidators("corrupt-main", [](MemoryFileOps& fs) {
            fs.putDurable(kPath, QByteArrayLiteral("{\"v\":\"to"));
            fs.putDurable(DurableFiles::lastGoodPath(kPath), doc("good"));
        });
    }

    void leftoverTempFiles() {
        allValidators("leftover-temp", [](MemoryFileOps& fs) {
            fs.putDurable(kPath, doc("old"));
            fs.putDurable(DurableFiles::tempPath(kPath), QByteArrayLiteral("{\"v\":\"half"));
            fs.putDurable(DurableFiles::tempPath(DurableFiles::lastGoodPath(kPath)), QByteArrayLiteral("garbage"));
        });
    }

    void secondWriteAfterFirst() {
        // Two saves in a row from one process; the cut lands anywhere in the second.
        allValidators("second-save", [](MemoryFileOps& fs) {
            fs.putDurable(kPath, doc("v1"));
            DurableFiles df(fs);
            if (!df.writeDurable(kPath, doc("v2"))) qFatal("setup write failed");
        });
    }

    void cutDuringReadAsideCopy() {
        // readDurable writes only the aside copy; a cut there must not change what the next reader gets.
        const Setup setup = [](MemoryFileOps& fs) {
            fs.putDurable(kPath, QByteArrayLiteral("{\"v\":\"to"));
            fs.putDurable(DurableFiles::lastGoodPath(kPath), doc("good"));
        };
        MemoryFileOps ref;
        setup(ref);
        {
            DurableFiles df(ref);
            QVERIFY(df.readDurable(kPath, jsonCheck).ok());
        }
        int states = 0;
        for (int k = 0; k < ref.steps(); ++k) {
            MemoryFileOps fs;
            setup(fs);
            fs.failAfterSteps(k);
            fs.setPartialWriteBytes(3);
            {
                DurableFiles df(fs);
                (void)df.readDurable(kPath, jsonCheck);
            }
            for (const auto& s : fs.powerCutStates()) {
                ++states;
                QCOMPARE(observe(*s, jsonCheck), doc("good"));
            }
        }
        QVERIFY(states > 0);
    }

    void harnessDetectsNaiveInPlaceWrite() {
        // Negative control: writing the main file in place (no temp, no rename) MUST be caught.
        const QByteArray next = doc("new-value");
        const Tally t = runHarness([](MemoryFileOps& fs) { fs.putDurable(kPath, doc("old")); }, next, Validator(jsonCheck),
                                   [&](MemoryFileOps& fs, const Validator&) -> common::Status {
                                       auto f = fs.createTruncate(kPath);
                                       if (!f) return f.error();
                                       auto file = std::move(f).value();
                                       common::Status s = file->write(next);
                                       if (s) s = file->flush();
                                       if (s) s = file->close();
                                       return s;
                                   });
        qInfo("naive in-place writer: violations=%d first=%s", t.violations, qPrintable(t.first));
        QVERIFY(t.violations > 0);
    }

    void harnessDetectsRenameWithoutFlush() {
        // Negative control: temp + rename but no flush of the data: a cut can leave the renamed file empty or torn.
        const QByteArray next = doc("new-value");
        const Tally t = runHarness([](MemoryFileOps& fs) { fs.putDurable(kPath, doc("old")); }, next, Validator(),
                                   [&](MemoryFileOps& fs, const Validator&) -> common::Status {
                                       auto f = fs.createTruncate(DurableFiles::tempPath(kPath));
                                       if (!f) return f.error();
                                       auto file = std::move(f).value();
                                       common::Status s = file->write(next);
                                       if (s) s = file->close();
                                       if (s) s = fs.replace(DurableFiles::tempPath(kPath), kPath);
                                       if (s) s = fs.syncDir(kDir);
                                       return s;
                                   });
        qInfo("rename-without-flush writer: violations=%d first=%s", t.violations, qPrintable(t.first));
        QVERIFY(t.violations > 0);
    }

    void harnessDetectsMissingDirSync() {
        // Negative control: without the directory sync the rename can be lost after the write reported success.
        const QByteArray next = doc("new-value");
        const Tally t = runHarness([](MemoryFileOps& fs) { fs.putDurable(kPath, doc("old")); }, next, Validator(),
                                   [&](MemoryFileOps& fs, const Validator&) -> common::Status {
                                       auto f = fs.createTruncate(DurableFiles::tempPath(kPath));
                                       if (!f) return f.error();
                                       auto file = std::move(f).value();
                                       common::Status s = file->write(next);
                                       if (s) s = file->flush();
                                       if (s) s = file->close();
                                       if (s) s = fs.replace(DurableFiles::tempPath(kPath), kPath);
                                       return s;
                                   });
        qInfo("no-dir-sync writer: violations=%d first=%s", t.violations, qPrintable(t.first));
        QVERIFY(t.violations > 0);
    }
};

QTEST_APPLESS_MAIN(TestStoragePowerCut)
#include "test_storage_power_cut.moc"
