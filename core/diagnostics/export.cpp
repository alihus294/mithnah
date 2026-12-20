#include "diagnostics/export.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStorageInfo>
#include <QSysInfo>

#include "common/civil_date.h"
#include "log/redact.h"

namespace mithnah::diagnostics {

namespace {

constexpr qint64 kMaxUnreadableConfigBytes = 256 * 1024;
// File names live in constants: a bare "config.json" next to fail(...) would look like an error code to the catalogue scan.
const QString kConfigFile = QStringLiteral("config.json");
const QString kUnreadableConfigFile = QStringLiteral("config-unreadable.txt");
const QString kSystemFile = QStringLiteral("system.txt");
const QString kReadmeFile = QStringLiteral("README.txt");

QJsonValue sanitiseValue(const QJsonValue& v);

QJsonObject sanitiseObject(const QJsonObject& o) {
    QJsonObject out;
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (log::isSensitiveKey(it.key())) continue;
        out.insert(it.key(), sanitiseValue(it.value()));
    }
    return out;
}

QJsonValue sanitiseValue(const QJsonValue& v) {
    if (v.isObject()) return sanitiseObject(v.toObject());
    if (v.isArray()) {
        QJsonArray out;
        for (const QJsonValue& e : v.toArray()) out.append(sanitiseValue(e));
        return out;
    }
    if (v.isString()) return log::redact(v.toString());
    return v;
}

bool writeFile(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (f.write(bytes) != bytes.size()) return false;
    if (!f.flush()) return false;
    f.close();
    return f.error() == QFileDevice::NoError;
}

QString two(int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); }

}  // namespace

QByteArray sanitiseConfigJson(const QByteArray& json, bool* ok) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (ok) *ok = false;
        return QByteArray();
    }
    if (ok) *ok = true;
    return QJsonDocument(sanitiseObject(doc.object())).toJson(QJsonDocument::Indented);
}

common::Result<DiagnosticsResult> exportDiagnostics(const DiagnosticsRequest& request, const common::Clock& osClock) {
    using common::Result;
    const QDir dest(request.destinationDir);
    if (request.destinationDir.isEmpty() || !dest.exists()) {
        return Result<DiagnosticsResult>::failure("diagnostics.destination_unavailable",
                                                  "destination folder does not exist: " + request.destinationDir.toStdString());
    }

    const common::ClockReading now = osClock.read();
    const common::CivilDateTime w = now.wall;
    const QString stamp = QStringLiteral("%1%2%3-%4%5%6")
                              .arg(w.date.y, 4, 10, QLatin1Char('0')).arg(two(w.date.m)).arg(two(w.date.d))
                              .arg(two(w.hour)).arg(two(w.minute)).arg(two(w.second));
    const QString baseName = QStringLiteral("mithnah-diagnostics-") + stamp;
    QString folderName = baseName;
    bool created = false;
    for (int n = 2; n <= 100 && !(created = dest.mkdir(folderName)); ++n) {
        if (!dest.exists(folderName)) break;  // mkdir failed for another reason: stop, do not loop over a read-only stick
        folderName = baseName + QStringLiteral("-") + QString::number(n);
    }
    if (!created) {
        return Result<DiagnosticsResult>::failure("diagnostics.destination_unavailable",
                                                  "cannot create a folder in " + request.destinationDir.toStdString());
    }

    DiagnosticsResult result;
    result.folder = dest.absoluteFilePath(folderName);
    const QDir out(result.folder);
    auto fail = [&](const QString& what) {
        QDir(result.folder).removeRecursively();
        return Result<DiagnosticsResult>::failure("diagnostics.write_failed", "cannot write " + what.toStdString());
    };
    auto put = [&](const QString& rel, const QByteArray& bytes) {
        if (!writeFile(out.filePath(rel), bytes)) return false;
        result.files << rel;
        return true;
    };

    // 1. logs: every *.log in the log folder, through the redactor (the allowlist is the name pattern)
    int logCount = 0;
    if (!request.logDir.isEmpty() && QDir(request.logDir).exists()) {
        if (!out.mkdir(QStringLiteral("logs"))) return fail(QStringLiteral("logs/"));
        const QFileInfoList logs = QDir(request.logDir).entryInfoList(QStringList() << QStringLiteral("*.log"), QDir::Files, QDir::Name);
        for (const QFileInfo& info : logs) {
            QFile f(info.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly)) {
                result.notes << QStringLiteral("log file could not be read and was left out: ") + info.fileName();
                continue;
            }
            const QByteArray bytes = f.readAll();
            if (!put(QStringLiteral("logs/") + info.fileName(), log::redactUtf8(bytes))) return fail(info.fileName());
            ++logCount;
        }
    } else {
        result.notes << QStringLiteral("no log folder");
    }

    // 2. config: the MAIN file only, never its .last-good / .tmp / .corrupt-N siblings
    if (!request.configPath.isEmpty() && QFileInfo(request.configPath).isFile()) {
        QFile f(request.configPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = f.readAll();
            bool ok = false;
            const QByteArray clean = sanitiseConfigJson(bytes, &ok);
            if (ok) {
                if (!put(kConfigFile, clean)) return fail(kConfigFile);
            } else {
                const QByteArray head = bytes.left(static_cast<int>(kMaxUnreadableConfigBytes));
                if (!put(kUnreadableConfigFile, log::redactUtf8(head))) return fail(kUnreadableConfigFile);
                result.notes << QStringLiteral("config file is not valid JSON: its text was exported redacted as config-unreadable.txt");
            }
        } else {
            result.notes << QStringLiteral("config file could not be read");
        }
    } else {
        result.notes << QStringLiteral("no config file");
    }

    // 3. system.txt and README.txt
    const QStorageInfo storage(request.destinationDir);
    QStringList sys;
    sys << QStringLiteral("app_version=") + request.appVersion
        << QStringLiteral("app_revision=") + request.appRevision
        << QStringLiteral("qt_runtime=") + QString::fromLatin1(qVersion())
        << QStringLiteral("os=") + QSysInfo::prettyProductName()
        << QStringLiteral("cpu=") + QSysInfo::currentCpuArchitecture()
        << QStringLiteral("exported_at_wall=%1-%2-%3T%4:%5:%6").arg(w.date.y, 4, 10, QLatin1Char('0')).arg(two(w.date.m)).arg(two(w.date.d))
               .arg(two(w.hour)).arg(two(w.minute)).arg(two(w.second))
        << QStringLiteral("os_offset_seconds=") + QString::number(now.osOffsetSeconds)
        << QStringLiteral("destination_free_bytes=") + QString::number(storage.isValid() ? storage.bytesAvailable() : -1)
        << QStringLiteral("log_files=") + QString::number(logCount);
    for (const QString& note : result.notes) sys << QStringLiteral("note=") + note;
    if (!put(kSystemFile, (sys.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8())) return fail(kSystemFile);

    const QString readme = QStringLiteral(
        "هذا المجلد نسخة من سجلات التطبيق وإعداداته، بدون الرقم السري ولا أي مفاتيح. سلّمه للدعم الفني. لا يُرسل التطبيق شيئاً بنفسه.\n"
        "This folder is a copy of the Mithnah app logs and settings, without the PIN or any keys. Give it to support. "
        "The app never sends anything by itself.\n");
    if (!put(kReadmeFile, readme.toUtf8())) return fail(kReadmeFile);

    return result;
}

}  // namespace mithnah::diagnostics
