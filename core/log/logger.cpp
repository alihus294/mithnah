#include "log/logger.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

#include <atomic>
#include <cstdlib>

#include "common/civil_date.h"
#include "log/redact.h"

namespace mithnah::log {

namespace {

constexpr std::int64_t kReopenIntervalMs = 5000;

const char* levelName(Level l) {
    switch (l) {
        case Level::Debug: return "DEBUG";
        case Level::Info: return "INFO ";
        case Level::Warning: return "WARN ";
        case Level::Critical: return "CRIT ";
    }
    return "INFO ";
}

QString sanitiseCategory(const QString& category) {
    QString out;
    for (const QChar c : category) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '.' || u == '_' || u == '-';
        out.append(ok ? c : QLatin1Char('_'));
    }
    return out.isEmpty() ? QStringLiteral("-") : out.left(64);
}

// One event per line: every control character, and the Unicode line separators, become a visible escape.
QString escapeControls(const QString& text) {
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        const ushort u = c.unicode();
        if (u == '\n') out += QStringLiteral("\\n");
        else if (u == '\r') out += QStringLiteral("\\r");
        else if (u == '\t') out += QStringLiteral("\\t");
        else if (u < 0x20 || u == 0x7f || u == 0x85 || u == 0x2028 || u == 0x2029)
            out += QStringLiteral("\\u%1").arg(u, 4, 16, QLatin1Char('0'));
        else out.append(c);
    }
    return out;
}

QByteArray capBytes(QByteArray line, int maxBytesWithoutNewline) {
    if (line.size() <= maxBytesWithoutNewline) return line;
    static const QByteArray kSuffix = QByteArrayLiteral(" ...[truncated]");
    int cut = maxBytesWithoutNewline - kSuffix.size();
    if (cut < 0) cut = 0;
    while (cut > 0 && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) --cut;  // do not cut inside a UTF-8 sequence
    line.truncate(cut);
    line += kSuffix;
    return line;
}

}  // namespace

Logger::Logger(const common::Clock& osClock, LoggerOptions options)
    : osClock_(osClock), options_(std::move(options)), minLevel_(options_.minLevel) {
    if (options_.fileCount < 1) options_.fileCount = 1;
    if (options_.maxFileBytes < 64) options_.maxFileBytes = 64;
    const int half = static_cast<int>(options_.maxFileBytes / 2);
    if (options_.maxLineBytes > half) options_.maxLineBytes = half;
    if (options_.maxLineBytes < 64) options_.maxLineBytes = 64;
}

Logger::~Logger() { close(); }

QString Logger::filePath(int index) const {
    const QString name = index == 0 ? options_.baseName + QStringLiteral(".log")
                                    : options_.baseName + QStringLiteral(".") + QString::number(index) + QStringLiteral(".log");
    return QDir(options_.directory).filePath(name);
}

QString Logger::currentFilePath() const { return filePath(0); }

QStringList Logger::existingFiles() const {
    QStringList out;
    for (int i = 0; i < options_.fileCount; ++i)
        if (QFileInfo::exists(filePath(i))) out << filePath(i);
    return out;
}

common::Status Logger::open() {
    QMutexLocker lock(&mutex_);
    lastOpenAttemptMs_ = osClock_.nowUtc().ms;
    if (ensureOpenLocked()) return common::Status::success();
    return common::Status::failure("log.open_failed", "cannot open the log file in " + options_.directory.toStdString());
}

void Logger::close() {
    QMutexLocker lock(&mutex_);
    if (file_.isOpen()) file_.close();
}

void Logger::setMinLevel(Level level) {
    QMutexLocker lock(&mutex_);
    minLevel_ = level;
}

std::int64_t Logger::droppedLines() const {
    QMutexLocker lock(&mutex_);
    return dropped_;
}

bool Logger::ensureOpenLocked() {
    if (file_.isOpen()) return true;
    if (options_.directory.isEmpty()) return false;
    if (!QDir().mkpath(options_.directory)) return false;
    file_.setFileName(filePath(0));
    if (!file_.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Unbuffered)) return false;
    size_ = file_.size();
    return true;
}

// Called with the file open and full. Windows cannot rename an open file, so close first. Order: delete the oldest, shift the rest up,
// move the current file to .1. If the current file cannot be moved (a scanner holds it), truncate it in place: the log stays bounded
// and only the lines of this one file are lost.
bool Logger::rotateLocked() {
    if (file_.isOpen()) file_.close();
    const int last = options_.fileCount - 1;
    if (last >= 1) {
        QFile::remove(filePath(last));
        for (int i = last - 1; i >= 1; --i) {
            if (QFileInfo::exists(filePath(i))) QFile::rename(filePath(i), filePath(i + 1));
        }
        const bool moved = QFile::rename(filePath(0), filePath(1));
        if (!moved && QFileInfo::exists(filePath(0))) {
            QFile trunc(filePath(0));
            if (!trunc.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        }
    } else {
        QFile trunc(filePath(0));  // fileCount == 1: the one file is simply restarted
        if (!trunc.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    }
    file_.setFileName(filePath(0));
    if (!file_.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Unbuffered)) return false;
    size_ = file_.size();
    return size_ == 0 || size_ < options_.maxFileBytes;
}

void Logger::writeLineLocked(const QByteArray& line) {
    if (!file_.isOpen()) {
        const std::int64_t now = osClock_.nowUtc().ms;
        const bool due = lastOpenAttemptMs_ < 0 || now - lastOpenAttemptMs_ >= kReopenIntervalMs || now < lastOpenAttemptMs_;
        if (!due) {
            ++dropped_;
            return;
        }
        lastOpenAttemptMs_ = now;
        if (!ensureOpenLocked()) {
            ++dropped_;
            return;
        }
    }
    if (size_ > 0 && size_ + line.size() > options_.maxFileBytes) {
        if (!rotateLocked()) {
            if (file_.isOpen()) file_.close();
            ++dropped_;
            return;
        }
    }
    const qint64 n = file_.write(line);
    if (n != line.size()) {
        // A short write (disk full) leaves a torn line; end it so the next line starts clean, then count the loss.
        ++dropped_;
        file_.close();
        size_ = 0;
        return;
    }
    size_ += n;
}

void Logger::log(Level level, const QString& category, const QString& message) {
    {
        QMutexLocker lock(&mutex_);
        if (static_cast<int>(level) < static_cast<int>(minLevel_)) return;
    }
    const common::CivilDateTime t = common::utcFieldsFromUtcMs(osClock_.nowUtc());
    const QString stamp = QStringLiteral("%1-%2-%3T%4:%5:%6.%7Z")
                              .arg(t.date.y, 4, 10, QLatin1Char('0'))
                              .arg(t.date.m, 2, 10, QLatin1Char('0'))
                              .arg(t.date.d, 2, 10, QLatin1Char('0'))
                              .arg(t.hour, 2, 10, QLatin1Char('0'))
                              .arg(t.minute, 2, 10, QLatin1Char('0'))
                              .arg(t.second, 2, 10, QLatin1Char('0'))
                              .arg(t.millisecond, 3, 10, QLatin1Char('0'));
    const QString body = escapeControls(redact(message));
    QByteArray line = (stamp + QLatin1Char(' ') + QLatin1String(levelName(level)) + QLatin1Char(' ') + sanitiseCategory(category) +
                       QLatin1Char(' ') + body)
                          .toUtf8();
    line = capBytes(line, options_.maxLineBytes - 1);
    line += '\n';
    QMutexLocker lock(&mutex_);
    writeLineLocked(line);
}

namespace {

std::atomic<Logger*> g_logger{nullptr};
QtMessageHandler g_previous = nullptr;

void qtHandler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    thread_local bool inHandler = false;  // a logger that itself emitted a Qt message must not recurse
    Logger* logger = g_logger.load();
    if (logger != nullptr && !inHandler) {
        inHandler = true;
        Level level = Level::Info;
        switch (type) {
            case QtDebugMsg: level = Level::Debug; break;
            case QtInfoMsg: level = Level::Info; break;
            case QtWarningMsg: level = Level::Warning; break;
            case QtCriticalMsg:
            case QtFatalMsg: level = Level::Critical; break;
        }
        const QString category = (context.category == nullptr || QLatin1String(context.category) == QLatin1String("default"))
                                     ? QStringLiteral("qt")
                                     : QString::fromLatin1(context.category);
        logger->log(level, category, message);
        inHandler = false;
    }
    if (type == QtFatalMsg) std::abort();  // the default handler would; a replaced one must too
}

}  // namespace

void installQtMessageHandler(Logger* logger) {
    if (logger == nullptr) {
        removeQtMessageHandler();
        return;
    }
    g_logger.store(logger);
    const QtMessageHandler prev = qInstallMessageHandler(qtHandler);
    if (prev != qtHandler) g_previous = prev;
}

void removeQtMessageHandler() {
    g_logger.store(nullptr);
    qInstallMessageHandler(g_previous);
    g_previous = nullptr;
}

}  // namespace mithnah::log
