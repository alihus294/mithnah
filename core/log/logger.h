// The application log (work order 3D, CONVENTIONS section 5): plain append, rotating 5 x 1 MB, never on the console, never fatal.
//
// Files in `directory` (default base name "mithnah"):
//   mithnah.log    the current file
//   mithnah.1.log  the previous one ... mithnah.4.log the oldest. When the current file would exceed maxFileBytes it becomes .1, every
//                  older file moves one up, and the oldest is deleted: at most fileCount files, each at most maxFileBytes (a line is never
//                  split across two files), so the folder never exceeds fileCount x maxFileBytes (5 MB by default).
// One line = one event:  2026-12-12T10:11:12.345Z INFO  mithnah.config event=config.write result=ok bytes=1234
//   - the time is UTC from the injected Clock; the level is DEBUG/INFO/WARN/CRIT; the category is "mithnah.<module>".
//   - the message is passed through redact() first (PINs, tokens, pairing codes, #p= fragments, hashes never reach the disk), then CR, LF
//     and every other control character are escaped (a message cannot forge a second line), then the line is capped (maxLineBytes).
// Logging never fails the caller: no exception, no return value to check, no log line about a logging failure, no console output. If
// the file cannot be opened or rotated, lines are counted in droppedLines() and a reopen is tried again later (every 5 s of real time).
// Thread-safe (workers log too): one mutex around the file; a call does one write and no waiting on anything else.
// The caller must not put Arabic user text, PINs or tokens in messages (CONVENTIONS 5); redaction is the safety net, not the policy.
#pragma once

#include <QMutex>
#include <QString>
#include <QStringList>
#include <QFile>

#include <cstdint>

#include "common/clock.h"
#include "common/result.h"

namespace mithnah::log {

enum class Level { Debug = 0, Info = 1, Warning = 2, Critical = 3 };

struct LoggerOptions {
    QString directory;                       ///< e.g. %APPDATA%\Mithnah\logs; created by open() when missing
    QString baseName = QStringLiteral("mithnah");
    std::int64_t maxFileBytes = 1024 * 1024; ///< "1 MB" is 1 MiB
    int fileCount = 5;                       ///< current file + (fileCount - 1) older ones
    Level minLevel = Level::Info;
    /// Longest line in bytes, newline included (a longer message is cut and ends in " ...[truncated]"). Never more than half a file.
    int maxLineBytes = 8192;
};

class Logger {
public:
    /// `osClock`, the raw clock of this PC, must outlive the logger.
    Logger(const common::Clock& osClock, LoggerOptions options);
    ~Logger();
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    /// Creates the directory and opens the current file (appending; its size counts towards the next rotation). Error "log.open_failed".
    /// Calling it again after a failure is fine; log() also retries on its own.
    common::Status open();
    void close();

    void log(Level level, const QString& category, const QString& message);
    void debug(const QString& category, const QString& message) { log(Level::Debug, category, message); }
    void info(const QString& category, const QString& message) { log(Level::Info, category, message); }
    void warning(const QString& category, const QString& message) { log(Level::Warning, category, message); }
    void critical(const QString& category, const QString& message) { log(Level::Critical, category, message); }

    void setMinLevel(Level level);
    /// Lines lost because the log file was unavailable.
    std::int64_t droppedLines() const;
    QString currentFilePath() const;
    /// Existing log files, newest first (current, .1, .2, ...).
    QStringList existingFiles() const;
    /// Path of file number `index` (0 = current).
    QString filePath(int index) const;

private:
    bool ensureOpenLocked();
    bool rotateLocked();
    void writeLineLocked(const QByteArray& line);

    const common::Clock& osClock_;
    LoggerOptions options_;
    mutable QMutex mutex_;
    QFile file_;
    std::int64_t size_ = 0;
    std::int64_t dropped_ = 0;
    std::int64_t lastOpenAttemptMs_ = -1;  ///< Clock::monotonicMs()
    Level minLevel_;
};

/// Routes every qDebug/qInfo/qWarning/qCritical (and qFatal, which still aborts) into `logger` and nothing to the console. The category
/// of a Qt message is its logging category ("mithnah.prayer"), or "qt" for the default one. `logger` must outlive the handler; pass
/// nullptr or call removeQtMessageHandler() to restore the previous handler.
void installQtMessageHandler(Logger* logger);
void removeQtMessageHandler();

}  // namespace mithnah::log
