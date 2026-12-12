#include "integration/legacy_migration.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include "legacy_import/config_v3.h"
#include "legacy_import/errors.h"
#include "legacy_import/first_run.h"
#include "storage/atomic_file.h"

namespace mithnah::integration {

namespace {

/// The real file operations with a limit on all pauses together: the import modules retry every locked file for up to 750 ms, too long on
/// the UI thread.
class LimitedPauses final : public storage::FileOps {
public:
    LimitedPauses(storage::FileOps& inner, int budgetMs) : inner_(inner), left_(budgetMs) {}
    common::Result<QByteArray> readAll(const QString& path) override { return inner_.readAll(path); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& path) override { return inner_.createTruncate(path); }
    common::Status replace(const QString& from, const QString& to) override { return inner_.replace(from, to); }
    common::Status syncDir(const QString& dir) override { return inner_.syncDir(dir); }
    common::Status remove(const QString& path) override { return inner_.remove(path); }
    bool exists(const QString& path) override { return inner_.exists(path); }
    common::Result<QStringList> listFiles(const QString& dir) override { return inner_.listFiles(dir); }
    void pause(int ms) override {
        const int now = std::min(ms, left_);
        left_ -= now;
        if (now > 0) inner_.pause(now);
    }

private:
    storage::FileOps& inner_;
    int left_;
};

QByteArray readContent(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QStringList marjaIds(const QByteArray& json) {
    QStringList ids;
    const QJsonArray rows = QJsonDocument::fromJson(json).object().value(QStringLiteral("marjas")).toArray();
    for (const QJsonValue& row : rows) {
        const QString id = row.toObject().value(QStringLiteral("id")).toString();
        if (!id.isEmpty()) ids << id;
    }
    return ids;
}

/// What the operator must hear about, most important first. The others (a zone taken from the city, GPS details) only go to the log.
QStringList worthTelling(const std::vector<legacy_import::Notice>& notices) {
    using namespace legacy_import;
    QStringList out;
    for (const char* code : {kNoticeLocationInvalid, kNoticeAdjustmentReset, kNoticeCalendarDayShift, kNoticeHijriOffsetDropped, kNoticeKioskLockOff,
                             kNoticePinDropped, kNoticeMarjaUnknown, kNoticeTextDropped, kNoticeLocationNameReplaced}) {
        const bool there = std::any_of(notices.begin(), notices.end(), [code](const Notice& n) { return n.code == QLatin1String(code); });
        if (there) out << QLatin1String(code);
    }
    return out;
}

QString text(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

LegacyMigration::LegacyMigration(Deps deps, QObject* parent)
    : QObject(parent), d_(std::move(deps)), legacyConfig_(d_.dataDir + QStringLiteral("/prayer-config.json")) {
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, [this] {
        const Result r = importNow();
        if (r == Result::Imported) emit importedLate();
        else if (r == Result::Retry) scheduleRetries(std::min(retryMs_ * 2, kRetryMaxMs));
    });
}

LegacyMigration::Result LegacyMigration::finish(Result r, const QString& code) {
    result_ = r;
    errorCode_ = code;
    if (r == Result::Retry || r == Result::Failed)
        d_.logger->warning(QStringLiteral("legacy"), QStringLiteral("import %1: %2").arg(r == Result::Retry ? QStringLiteral("postponed") : QStringLiteral("failed"), code));
    return r;
}

LegacyMigration::Result LegacyMigration::importNow() {
    notices_.clear();
    if (!d_.config->isFirstRun() || !d_.files->exists(legacyConfig_)) return finish(Result::NotNeeded);
    LimitedPauses files(*d_.files, kMaxPauseMs);

    const auto backups = files.listFiles(d_.config->backupDir());
    if (backups.ok() && !backups.value().isEmpty()) {
        d_.logger->warning(QStringLiteral("legacy"), QStringLiteral("no import: backups of a newer config exist"));
        return finish(Result::NotNeeded);
    }

    const auto cities = legacy_import::CityIndex::fromJson(readContent(d_.contentDir + QStringLiteral("/data/cities.json")));
    const QStringList marjas = marjaIds(readContent(d_.contentDir + QStringLiteral("/data/marjas.json")));
    // Without the tables the mapping would lose the zone and the marja for good. Nothing is saved, so a repaired installation imports.
    if (!cities.ok() || marjas.isEmpty()) return finish(Result::Failed, QLatin1String(legacy_import::kErrCityTable));

    const auto read = legacy_import::importOnFirstRun(files, d_.config->configPath(), legacyConfig_, {cities.value(), marjas});
    if (!read.ok()) {
        const std::string& code = read.error().code;
        const bool passing = code == legacy_import::kErrTransient || code == legacy_import::kErrIo;
        return finish(passing ? Result::Retry : Result::Failed, text(code));
    }
    if (read.value().outcome != legacy_import::FirstRunOutcome::Imported || !read.value().imported) return finish(Result::NotNeeded);
    const legacy_import::ImportedConfig& imported = *read.value().imported;
    const auto config = legacy_import::toConfigV3(imported.config);
    if (!config.ok()) return finish(Result::Failed, text(config.error().code));

    copyLogo(files);   // before the save: after it nothing would repeat the copy
    const auto saved = d_.config->replaceAll(config.value(), config::Origin::Import);
    if (!saved.ok()) return finish(Result::Retry, text(saved.error().code));

    notices_ = worthTelling(imported.notices);
    for (const legacy_import::Notice& n : imported.notices)
        d_.logger->info(QStringLiteral("legacy"), QStringLiteral("notice %1 field=%2 %3").arg(n.code, n.field, n.detail));
    return finish(Result::Imported);
}

void LegacyMigration::copyLogo(storage::FileOps& files) {
    const QString from = d_.dataDir + QStringLiteral("/mosque-logo.png");
    const QString to = d_.dataDir + QStringLiteral("/logo.png");
    if (files.exists(to) || !files.exists(from)) return;
    const auto bytes = files.readAll(from);
    common::Status s = bytes.ok() ? common::Status() : common::Status(bytes.error());
    const QString temp = storage::DurableFiles::tempPath(to);
    if (s.ok()) {
        auto out = files.createTruncate(temp);
        s = out.ok() ? common::Status() : common::Status(out.error());
        if (s.ok()) s = out.value()->write(bytes.value());
        if (s.ok()) s = out.value()->flush();
        if (s.ok()) s = out.value()->close();
        if (s.ok()) s = files.replace(temp, to);
        if (s.ok()) s = files.syncDir(d_.dataDir);
    }
    // The settings matter more than the picture, which can be chosen again in the settings.
    if (!s.ok()) d_.logger->warning(QStringLiteral("legacy"), QStringLiteral("logo not copied: %1").arg(text(s.error().code)));
}

void LegacyMigration::scheduleRetries(int firstMs) {
    if (result_ != Result::Retry) return;
    retryMs_ = firstMs;
    retry_.start(retryMs_);
}

bool LegacyMigration::cleanUp() {
    using S = config::LoadState;
    const S state = d_.config->state();
    if (state != S::Loaded && state != S::RestoredFromLastGood && state != S::RestoredFromBackup) return true;   // no saved config yet
    LimitedPauses files(*d_.files, 0);
    if (!files.exists(d_.config->configPath())) return true;
    QStringList failed;
    if (files.exists(legacyConfig_)) {
        const auto pin = legacy_import::removeLegacyPinHash(files, legacyConfig_);
        if (!pin.ok()) failed << text(pin.error().code);
    }
    const auto copies = legacy_import::removeLegacyCorruptCopies(files, legacyConfig_);
    if (!copies.ok()) failed << text(copies.error().code);
    else if (copies.value().failed > 0) failed << QStringLiteral("copies=%1").arg(copies.value().failed);
    const auto temps = legacy_import::removeLegacyTempFiles(files, legacyConfig_);
    if (!temps.ok()) failed << text(temps.error().code);
    else if (temps.value().failed > 0) failed << QStringLiteral("temps=%1").arg(temps.value().failed);
    if (!failed.isEmpty()) d_.logger->warning(QStringLiteral("legacy"), QStringLiteral("cleanup postponed: %1").arg(failed.join(QLatin1Char(' '))));
    return failed.isEmpty();
}

}  // namespace mithnah::integration
