// MemoryFileOps: an in-memory file system with power-cut and fault injection, for tests of the storage module and of every store
// built on it (3A config, 3B secrets/session, 3C custom content). Not used by the shipped app.
//
// Model (the worst case POSIX allows; Windows with write-through is stricter):
//  - every file has VOLATILE bytes (what reads see) and DURABLE bytes (what survives a power cut); flush() copies volatile to durable;
//  - every directory has a VOLATILE and a DURABLE table of entries; create, replace and remove change the volatile table only,
//    syncDir() commits the directory's volatile table to its durable one.
// A power cut is simulated in two parts:
//  1. failAfterSteps(n): the first n calls succeed, call n+1 and every later one fail with kErrIo ("power cut"). A write() that is
//     cut may first append a prefix of its bytes (setPartialWriteBytes).
//  2. powerCutStates(): every disk state the cut can leave behind: each directory's table is its durable or its volatile version
//     (each rename may or may not have reached the disk), and each file whose volatile bytes were not flushed holds its durable
//     bytes or ANY prefix of its volatile bytes (torn write). Each returned MemoryFileOps is a rebooted machine.
#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QVector>

#include <memory>
#include <vector>

#include "storage/file_ops.h"

namespace mithnah::storage {

class MemoryFileOps final : public FileOps {
public:
    /// The kinds of call, for fault rules and step counting.
    enum class Op { ReadAll, Create, Write, Flush, Close, Replace, SyncDir, Remove, Exists, List };

    MemoryFileOps();
    ~MemoryFileOps() override;
    MemoryFileOps(const MemoryFileOps&) = delete;
    MemoryFileOps& operator=(const MemoryFileOps&) = delete;

    // --- FileOps ---
    common::Result<QByteArray> readAll(const QString& path) override;
    common::Result<std::unique_ptr<WritableFile>> createTruncate(const QString& path) override;
    common::Status replace(const QString& from, const QString& to) override;
    common::Status syncDir(const QString& dir) override;
    common::Status remove(const QString& path) override;
    bool exists(const QString& path) override;
    common::Result<QStringList> listFiles(const QString& dir) override;
    void pause(int ms) override;

    // --- test control ---
    /// Puts a fully durable file (data and directory entry), as if written long ago.
    void putDurable(const QString& path, const QByteArray& bytes);
    /// Every path that currently exists (volatile view), sorted.
    QVector<QString> paths() const;
    /// Forgets the calls counted so far (after a test's setup), so failAfterSteps() counts from here.
    void resetCounters() {
        steps_ = 0;
        log_.clear();
        pauses_.clear();
    }
    /// Calls made so far (every Op counts, pause() does not).
    int steps() const { return steps_; }
    /// The calls made so far, in order.
    const QVector<Op>& log() const { return log_; }
    /// Cut the power after `n` successful calls (n = 0: the first call already fails). -1 (default): never.
    void failAfterSteps(int n) { failAfter_ = n; }
    /// When the cut lands on a write(), append this many of its bytes first (clamped to the write's size).
    void setPartialWriteBytes(int n) { partialWrite_ = n; }
    bool powerCut() const { return cut_; }
    /// Makes the next `count` calls of kind `op` on `path` (empty: any path) fail with `code` (kErrTransient, kErrIo ...).
    void injectFailure(Op op, const QString& path, const char* code, int count);
    /// Drops every injected failure still pending (the file becomes readable/writable again).
    void clearFailures() { rules_.clear(); }
    /// Pauses requested so far, in order (the backoff schedule).
    const QVector<int>& pauses() const { return pauses_; }
    /// Every disk state the power cut can leave (see the file comment). Capped at `limit` states; the order is deterministic.
    std::vector<std::unique_ptr<MemoryFileOps>> powerCutStates(int limit = 20000) const;

private:
    friend class MemoryWritableFile;
    struct Inode {
        QByteArray volatileBytes;
        QByteArray durableBytes;
    };
    struct FailRule {
        Op op;
        QString path;
        QByteArray code;
        int remaining;
    };

    /// Counts the call and decides whether it may run: the power-cut check, then the injected failures.
    common::Status enter(Op op, const QString& path);
    static QString parentOf(const QString& path);

    QMap<QString, QMap<QString, int>> volatileDirs_;  // directory -> (full path -> inode id)
    QMap<QString, QMap<QString, int>> durableDirs_;
    QMap<int, Inode> inodes_;
    int nextInode_ = 1;
    int steps_ = 0;
    int failAfter_ = -1;
    int partialWrite_ = 0;
    bool cut_ = false;
    QVector<Op> log_;
    QVector<FailRule> rules_;
    QVector<int> pauses_;
};

}  // namespace mithnah::storage
