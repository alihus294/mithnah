#include "legacy_import/config_v3.h"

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

}  // namespace mithnah::legacy_import
