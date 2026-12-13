// Hand-over to work order 3A: the mapped legacy config as a config::Config for ConfigStore::replaceAll() (config_store.h: on
// LoadState::FirstRun the store has written nothing, the caller runs importOnFirstRun() and passes the result here).
// Also the settings screen's import of a settings file exported by the old app (phase 7, decision 5).
#pragma once

#include <QByteArray>
#include <QJsonObject>

#include <vector>

#include "common/result.h"
#include "config/schema.h"
#include "legacy_import/config_mapping.h"

namespace mithnah::legacy_import {

/// config::parseConfig(mappedConfigToJson(mapped)), refusing instead of repairing: any field parseConfig would have replaced by its
/// default, or any validateConfig() violation, fails with config::kErrInvalidValue naming the fields (a mapping bug, never user
/// data loss hidden behind a default). No hijriCorrection is set (the old global offset is dropped, DIRECTOR-VERDICT).
common::Result<config::Config> toConfigV3(const MappedConfig& mapped);

/// True when `json` is a settings file of the old app: its "export settings" wrote a plain copy of prayer-config.json. That file has no
/// marker of its own, so this asks for what every one of them has and nothing else does: no "format", a schemaVersion of at most 2 (or
/// none; a number or a string, read as the old app read it: Number(v) || 0, so "1" and "2" pass and "3" does not), a location with
/// two numbers and a method id. Anything else must not reach the legacy mapping, which turns every unknown
/// object into a complete set of defaults.
bool isLegacyExport(const QJsonObject& json);

struct LegacyExportImport {
    /// For ConfigStore::replaceAll().
    config::Config config;
    /// What did not come over unchanged (errors.h), for the operator. Never kNoticePinDropped: the PIN of this wall is not
    /// touched by an import. kNoticeKioskLockOff: the lock was on in the file and is off on this wall.
    std::vector<Notice> notices;
};

/// The bytes of such a file -> a valid v3 config, through the same mapping as the first-run import. `current` is the wall's config:
/// what the old app did not know is kept from it (updateAuto, and the Hijri month correction when the calendar stays the same), and so is
/// features.kioskLock, which goes with this wall's PIN.
/// "settingsPinHash" is ignored: neither the result nor an error message holds any of it. Works on bytes only; the operator's file is
/// not written. Like every import, the caller decides about onboardingCompleted.
/// Errors: kErrCorrupt (not JSON, or not a settings file of the old app), kErrTooLarge, kErrFutureSchema, config::kErrInvalidValue.
common::Result<LegacyExportImport> importLegacyExport(const QByteArray& bytes, const MappingContext& ctx, const config::Config& current);

}  // namespace mithnah::legacy_import
