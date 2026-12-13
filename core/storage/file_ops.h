// FileOps: the one seam between the storage module and the operating system (work order 3-0). Every file system call the durable
// write/read protocol makes goes through this interface, one call per step, so a test can stop the protocol after ANY step and
// simulate a power cut (memory_file_ops.h). Production uses platformFileOps(): win_file_ops.cpp (Win32 W calls) or
// posix_file_ops.cpp (open/write/fsync/rename).
//
// Error codes (Error::code) are the only ones the storage module produces; 3D's catalogue covers exactly this list.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <memory>

#include "common/result.h"

namespace mithnah::storage {

// --- error codes (stable "area.reason" strings) ---------------------------------------------------------------------------------
/// The file (or its directory) does not exist.
inline constexpr const char kErrNotFound[] = "storage.not_found";
/// The OS refused for a reason that normally passes (sharing violation, lock, antivirus scan, EINTR/EAGAIN/EBUSY). Retried with
/// backoff; when the retries run out it is reported as this code and is NEVER treated as corruption.
inline constexpr const char kErrTransient[] = "storage.transient";
/// The disk (or quota) is full.
inline constexpr const char kErrNoSpace[] = "storage.no_space";
/// Any other OS failure (bad sector, permission, unexpected error).
inline constexpr const char kErrIo[] = "storage.io";
/// readDurable: neither the main file nor the last-good copy is intact (the corrupt main has been copied aside).
inline constexpr const char kErrCorrupt[] = "storage.corrupt";
/// readDurable with ReadOptions::staleLastGood: main is missing or corrupt, and last-good is marked as out of date (ruling 75).
inline constexpr const char kErrLastGoodStale[] = "storage.last_good_stale";
/// writeDurable: the main file was judged Verdict::KeepUntouched (for example written by a newer app version) and is not replaced.
inline constexpr const char kErrReadOnly[] = "storage.read_only";
/// writeDurable: the caller's own check rejected the bytes it asked to write (programming error in the caller).
inline constexpr const char kErrInvalidPayload[] = "storage.invalid_payload";

/// A file opened for writing. Every call is one step of the protocol; close() does not imply flush().
class WritableFile {
public:
    virtual ~WritableFile() = default;
    /// Writes all of `bytes` at the current end (loops over short writes internally).
    virtual common::Status write(const QByteArray& bytes) = 0;
    /// Forces the file's data to stable storage: FlushFileBuffers (Windows), fsync (POSIX).
    virtual common::Status flush() = 0;
    /// Closes the handle. The destructor closes too (ignoring errors) when close() was not called.
    virtual common::Status close() = 0;
};

class FileOps {
public:
    virtual ~FileOps() = default;

    /// Whole file contents. kErrNotFound when it does not exist.
    virtual common::Result<QByteArray> readAll(const QString& path) = 0;
    /// Creates `path` (truncating an existing file) for writing. Not durable until flush() and, for the directory entry, syncDir().
    /// POSIX: the file is mode 0600 afterwards, also when it existed with another mode (ruling 10). Windows: the new file inherits
    /// the folder's ACL (the user profile's).
    virtual common::Result<std::unique_ptr<WritableFile>> createTruncate(const QString& path) = 0;
    /// Atomically renames `from` onto `to`, replacing `to` when it exists. Readers see the old or the new `to`, never a mix.
    /// Windows: MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); atomic, durability best effort (ruling 5).
    /// POSIX: rename(2); durable after syncDir() of the directory.
    virtual common::Status replace(const QString& from, const QString& to) = 0;
    /// Makes the directory's entries (creates, renames, removes) durable. POSIX: fsync of the directory. Windows: best effort
    /// FlushFileBuffers on a directory handle, failure ignored (ruling 5).
    virtual common::Status syncDir(const QString& dir) = 0;
    /// Removes a file. kErrNotFound when it does not exist.
    virtual common::Status remove(const QString& path) = 0;
    virtual bool exists(const QString& path) = 0;
    /// Names (not paths) of the regular files directly in `dir`, sorted; hidden files included, folders and links not. kErrNotFound when the directory
    /// does not exist.
    virtual common::Result<QStringList> listFiles(const QString& dir) = 0;
    /// Waits `ms` milliseconds between retries. Injected so tests never sleep and can assert the backoff schedule.
    virtual void pause(int ms) = 0;
};

/// The real file system of this platform. Stateless; the reference is valid for the whole process.
FileOps& platformFileOps();

namespace detail {
/// Maps a Win32 GetLastError() value to one of the codes above. Plain integers so the mapping is unit-tested on every platform.
const char* classifyWin32Error(unsigned long code);
/// Maps an errno value to one of the codes above.
const char* classifyErrno(int err);
/// FileOps::listFiles of both real platforms (QDir).
common::Result<QStringList> listFilesWithQt(const QString& dir);
}  // namespace detail

}  // namespace mithnah::storage
