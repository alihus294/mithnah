// Hand-over to work order 3A: the mapped legacy config as a config::Config for ConfigStore::replaceAll() (config_store.h: on
// LoadState::FirstRun the store has written nothing, the caller runs importOnFirstRun() and passes the result here).
#pragma once

#include "common/result.h"
#include "config/schema.h"
#include "legacy_import/config_mapping.h"

namespace mithnah::legacy_import {

/// config::parseConfig(mappedConfigToJson(mapped)), refusing instead of repairing: any field parseConfig would have replaced by its
/// default, or any validateConfig() violation, fails with config::kErrInvalidValue naming the fields (a mapping bug, never user
/// data loss hidden behind a default). No hijriCorrection is set (the old global offset is dropped, DIRECTOR-VERDICT).
common::Result<config::Config> toConfigV3(const MappedConfig& mapped);

}  // namespace mithnah::legacy_import
