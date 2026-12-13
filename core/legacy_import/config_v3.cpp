#include "legacy_import/config_v3.h"

#include <QJsonDocument>

#include <cmath>

#include "legacy_import/detail/js_value.h"
#include "legacy_import/errors.h"

namespace mithnah::legacy_import {

common::Result<config::Config> toConfigV3(const MappedConfig& mapped) {
    const config::ParseOutcome p = config::parseConfig(mappedConfigToJson(mapped));
    if (!p.issues.isEmpty()) {
        return common::Error{config::kErrInvalidValue,
                             "legacy mapping produced fields schema v3 repairs: " + p.issues.join(QLatin1Char(',')).toStdString()};
    }
    const QStringList bad = config::validateConfig(p.config);
    if (!bad.isEmpty()) {
        return common::Error{config::kErrInvalidValue,
                             "legacy mapping produced fields schema v3 rejects: " + bad.join(QLatin1Char(',')).toStdString()};
    }
    return p.config;
}

bool isLegacyExport(const QJsonObject& json) {
    if (json.contains(QLatin1String("format"))) return false;
    const QJsonValue version = json.value(QLatin1String("schemaVersion"));
    if (!version.isUndefined()) {
        // The old app wrote a number, and older builds a string ("1"); it read both as Number(v) || 0 (phase 7 ruling 109), as stage 1 does.
        if (!version.isDouble() && !version.isString()) return false;
        double v = detail::jsNumber(version);
        if (std::isnan(v)) v = 0;
        if (!(v >= 0 && v <= 2)) return false;
    }
    const QJsonObject location = json.value(QLatin1String("location")).toObject();
    return location.value(QLatin1String("lat")).isDouble() && location.value(QLatin1String("lng")).isDouble() &&
           json.value(QLatin1String("method")).isString();
}

common::Result<LegacyExportImport> importLegacyExport(const QByteArray& bytes, const MappingContext& ctx, const config::Config& current) {
    // Stage 1 first: it has the size limit and the precise errors (too large, not JSON, newer schema).
    const common::Result<ImportedConfig> imported = importLegacyConfig(bytes, ctx);
    if (!imported) return imported.error();
    if (!isLegacyExport(QJsonDocument::fromJson(bytes).object())) {
        return common::Error{kErrCorrupt, "JSON, but not a settings file of the old app"};
    }
    common::Result<config::Config> mapped = toConfigV3(imported.value().config);
    if (!mapped) return mapped.error();
    LegacyExportImport out;
    out.config = std::move(mapped).value();
    out.config.updateAuto = current.updateAuto;
    if (out.config.calendar == current.calendar) out.config.hijriCorrection = current.hijriCorrection;
    // The lock belongs to this wall's PIN, and the PIN is not imported: an old file neither switches it on nor opens a locked wall.
    out.config.features.kioskLock = current.features.kioskLock;
    for (const Notice& n : imported.value().notices) {
        if (n.code == QLatin1String(kNoticePinDropped)) continue;
        if (n.code == QLatin1String(kNoticeKioskLockOff) && current.features.kioskLock) continue;  // it was on there and is on here
        out.notices.push_back(n);
    }
    return out;
}

}  // namespace mithnah::legacy_import
