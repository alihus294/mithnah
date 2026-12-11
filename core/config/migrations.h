// Schema migrations of config.json: an ordered chain of steps vN -> vN+1 on the raw JSON object, ending at kSchemaVersion.
// Schema v3 is the first version this file has (the numbering continues the old prayer-config.json, whose v1/v2 are imported by
// the legacy importer, work order 3C, not migrated here), so the production chain is EMPTY today. The mechanism, the pre-migration
// backup and the "backup durable before the migrated file is written" rule are tested with synthetic chains (tests/unit/config).
#pragma once

#include <QJsonObject>

#include <functional>
#include <vector>

#include "common/result.h"

namespace mithnah::config {

struct MigrationStep {
    int from = 0;  ///< the step turns a version-`from` object into a version-`from + 1` object
    std::function<common::Result<QJsonObject>(const QJsonObject&)> apply;
};

class MigrationChain {
public:
    MigrationChain() = default;
    /// Steps must be consecutive and end at kSchemaVersion - 1 (otherwise the chain is unusable and minReadableVersion() is
    /// kSchemaVersion: older files are judged corrupt rather than half-migrated).
    explicit MigrationChain(std::vector<MigrationStep> steps);

    /// The chain shipped in this build (empty, see the file comment).
    static MigrationChain production();

    /// The oldest schemaVersion this chain can bring to kSchemaVersion.
    int minReadableVersion() const;
    /// Applies the steps from `fromVersion` up; each result gets "schemaVersion": from + 1. Error kErrMigration.
    common::Result<QJsonObject> migrate(const QJsonObject& json, int fromVersion) const;

private:
    std::vector<MigrationStep> steps_;
    bool usable_ = true;
};

}  // namespace mithnah::config
