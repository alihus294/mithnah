// DurableFiles on the REAL file system of the platform (posix_file_ops.cpp on Linux, win_file_ops.cpp on Windows CI): round trip,
// last-good rotation, corrupt main on disk, leftover temp files, an Arabic directory name (W APIs on Windows), the error mapping of
// real OS failures, and the per-file serial queue under concurrent writers with a concurrent reader.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "storage/atomic_file.h"
#include "storage/file_ops.h"

#ifndef Q_OS_WIN
#include <sys/stat.h>
#include <sys/types.h>
#endif

using namespace mithnah;
using namespace mithnah::storage;

namespace {

QByteArray slurp(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArrayLiteral("<missing>");
    return f.readAll();
}

void spit(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) qFatal("cannot write %s", qPrintable(path));
    f.write(bytes);
}

// A payload is "complete" when it is N copies of one letter followed by '#'. Anything torn breaks the pattern.
QByteArray payload(char letter, int n) { return QByteArray(n, letter) + '#'; }
Verdict patternCheck(const QByteArray& b) {
    if (b.size() < 2 || !b.endsWith('#')) return Verdict::Corrupt;
    for (int i = 0; i + 1 < b.size(); ++i)
        if (b[i] != b[0]) return Verdict::Corrupt;
    return Verdict::Intact;
}

/// Wraps the platform FileOps and records how many durable writes of the main file are in flight at once.
class OverlapProbe final : public FileOps {
public:
    explicit OverlapProbe(FileOps& inner) : inner_(inner) {}
    common::Result<QByteArray> readAll(const QString& p) override { return inner_.readAll(p); }
    common::Result<std::unique_ptr<WritableFile>> createTruncate(const QString& p) override {
        if (p.endsWith(QLatin1String("config.json.tmp"))) {
            const int now = ++inFlight_;
            int seen = maxInFlight_.load();
            while (now > seen && !maxInFlight_.compare_exchange_weak(seen, now)) {
            }
            std::this_thread::yield();
        }
        return inner_.createTruncate(p);
    }
    common::Status replace(const QString& from, const QString& to) override {
        common::Status s = inner_.replace(from, to);
        if (from.endsWith(QLatin1String("config.json.tmp"))) --inFlight_;
        return s;
    }
    common::Status syncDir(const QString& d) override { return inner_.syncDir(d); }
    common::Status remove(const QString& p) override { return inner_.remove(p); }
    bool exists(const QString& p) override { return inner_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return inner_.listFiles(d); }
    void pause(int ms) override { inner_.pause(ms); }
    int maxInFlight() const { return maxInFlight_.load(); }

private:
    FileOps& inner_;
    std::atomic<int> inFlight_{0};
    std::atomic<int> maxInFlight_{0};
};

}  // namespace

class TestStoragePlatform : public QObject {
    Q_OBJECT
private slots:
    void roundTripAndRotation() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        // An Arabic directory name: the Windows build must pass it through the W APIs intact.
        const QString dir = tmp.path() + QStringLiteral("/مئذنة");
        QVERIFY(QDir().mkpath(dir));
        const QString path = dir + QStringLiteral("/config.json");
        DurableFiles df(platformFileOps());

        common::Result<DurableRead> none = df.readDurable(path, patternCheck);
        QVERIFY(!none.ok());
        QCOMPARE(none.error().code, std::string(kErrNotFound));

        QVERIFY(df.writeDurable(path, payload('a', 100), patternCheck).ok());
        QVERIFY(df.writeDurable(path, payload('b', 5000), patternCheck).ok());
        QCOMPARE(slurp(path), payload('b', 5000));
        QCOMPARE(slurp(DurableFiles::lastGoodPath(path)), payload('a', 100));
        QVERIFY(!QFile::exists(DurableFiles::tempPath(path)));

        common::Result<DurableRead> r = df.readDurable(path, patternCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().source == Copy::Main);
        QCOMPARE(r.value().bytes, payload('b', 5000));
    }

    void corruptMainOnDisk() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/session.json");
        DurableFiles df(platformFileOps());
        QVERIFY(df.writeDurable(path, payload('a', 10), patternCheck).ok());
        QVERIFY(df.writeDurable(path, payload('b', 10), patternCheck).ok());
        spit(path, QByteArrayLiteral("bbbbb"));  // torn by something outside our control
        common::Result<DurableRead> r = df.readDurable(path, patternCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().source == Copy::LastGood);
        QCOMPARE(r.value().bytes, payload('a', 10));
        QCOMPARE(r.value().corruptAside, path + QStringLiteral(".corrupt-1"));
        QCOMPARE(slurp(path + QStringLiteral(".corrupt-1")), QByteArrayLiteral("bbbbb"));
        QVERIFY(df.writeDurable(path, payload('c', 10), patternCheck).ok());
        QCOMPARE(slurp(DurableFiles::lastGoodPath(path)), payload('a', 10));
        QVERIFY(QFile::exists(path + QStringLiteral(".corrupt-1")));
    }

    void leftoverTempIsIgnoredAndOverwritten() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/config.json");
        spit(path, payload('a', 10));
        spit(DurableFiles::tempPath(path), QByteArrayLiteral("half-writ"));
        DurableFiles df(platformFileOps());
        common::Result<DurableRead> r = df.readDurable(path, patternCheck);
        QVERIFY(r.ok());
        QCOMPARE(r.value().bytes, payload('a', 10));
        QVERIFY(df.writeDurable(path, payload('b', 10), patternCheck).ok());
        QCOMPARE(slurp(path), payload('b', 10));
        QVERIFY(!QFile::exists(DurableFiles::tempPath(path)));
    }

#ifndef Q_OS_WIN
    // Phase 4-6 ruling 10: every file the storage module writes is 0600 on POSIX, whatever the umask, including last-good and
    // corrupt-aside copies, and also when a leftover temp file already existed with a wider mode. (Windows: the data folder inherits
    // the user profile's ACL; nothing to test here.)
    void posixFilesAreOwnerOnly() {
        const mode_t oldMask = ::umask(0);
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/secrets.json");
        auto modeOf = [](const QString& p) -> int {
            struct stat st;
            if (::stat(QFile::encodeName(p).constData(), &st) != 0) return -1;
            return static_cast<int>(st.st_mode & 07777);
        };
        DurableFiles df(platformFileOps());
        // a leftover temp from an older build, world-writable
        spit(DurableFiles::tempPath(path), QByteArrayLiteral("x"));
        QVERIFY(QFile::setPermissions(DurableFiles::tempPath(path), QFile::Permissions(0x7777)));
        QVERIFY(df.writeDurable(path, payload('a', 10), patternCheck).ok());
        QVERIFY(df.writeDurable(path, payload('b', 10), patternCheck).ok());
        spit(path, QByteArrayLiteral("torn"));
        QVERIFY(df.readDurable(path, patternCheck).ok());  // copies the corrupt main aside
        QVERIFY(df.writeDurable(path, payload('c', 10), patternCheck).ok());
        ::umask(oldMask);
        QCOMPARE(modeOf(path), 0600);
        QCOMPARE(modeOf(DurableFiles::lastGoodPath(path)), 0600);
        QCOMPARE(modeOf(DurableFiles::corruptAsidePath(path, 1)), 0600);
        QVERIFY(!QFile::exists(DurableFiles::tempPath(path)));
        // created directly by the platform ops (temp files, aside copies, the legacy rewrite's temp)
        const QString direct = tmp.path() + QStringLiteral("/direct");
        spit(direct, QByteArrayLiteral("old"));
        QVERIFY(QFile::setPermissions(direct, QFile::Permissions(0x6666)));
        auto f = platformFileOps().createTruncate(direct);
        QVERIFY(f.ok());
        QCOMPARE(modeOf(direct), 0600);
    }
#endif

    void realOsErrorsMapToCodes() {
        QTemporaryDir tmp;
        FileOps& ops = platformFileOps();
        common::Result<QByteArray> missing = ops.readAll(tmp.path() + QStringLiteral("/nope"));
        QVERIFY(!missing.ok());
        QCOMPARE(missing.error().code, std::string(kErrNotFound));
        common::Result<std::unique_ptr<WritableFile>> noDir = ops.createTruncate(tmp.path() + QStringLiteral("/no/dir/x"));
        QVERIFY(!noDir.ok());
        QCOMPARE(noDir.error().code, std::string(kErrNotFound));
        QVERIFY(!ops.exists(tmp.path() + QStringLiteral("/nope")));
        common::Status rm = ops.remove(tmp.path() + QStringLiteral("/nope"));
        QVERIFY(!rm.ok());
        QCOMPARE(rm.error().code, std::string(kErrNotFound));
        QVERIFY(ops.syncDir(tmp.path()).ok());
    }

    void oneSerialQueuePerFile() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + QStringLiteral("/config.json");
        OverlapProbe probe(platformFileOps());
        DurableFiles df(probe);
        QVERIFY(df.writeDurable(path, payload('a', 64), patternCheck).ok());

        std::atomic<int> failures{0};
        std::atomic<int> tornReads{0};
        std::atomic<bool> done{false};
        std::vector<std::thread> writers;
        for (int t = 0; t < 4; ++t) {
            writers.emplace_back([&, t] {
                for (int i = 0; i < 25; ++i) {
                    const char letter = static_cast<char>('b' + (t * 25 + i) % 24);
                    if (!df.writeDurable(path, payload(letter, 64 + i), patternCheck)) ++failures;
                }
            });
        }
        // A reader that bypasses the lock (another process, say) must still only ever see complete files.
        std::thread reader([&] {
            while (!done.load()) {
                common::Result<QByteArray> b = platformFileOps().readAll(path);
                if (b && patternCheck(b.value()) != Verdict::Intact) ++tornReads;
                // Throttle only (not for correctness): on Windows an open reader makes the rename wait for a retry.
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        for (std::thread& w : writers) w.join();
        done = true;
        reader.join();

        QCOMPARE(failures.load(), 0);
        QCOMPARE(tornReads.load(), 0);
        QCOMPARE(probe.maxInFlight(), 1);
        common::Result<DurableRead> r = df.readDurable(path, patternCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().source == Copy::Main);
    }
};

QTEST_APPLESS_MAIN(TestStoragePlatform)
#include "test_storage_platform.moc"
