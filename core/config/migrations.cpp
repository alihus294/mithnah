#include "config/migrations.h"

#include <string>

#include "config/schema.h"

namespace mithnah::config {

MigrationChain::MigrationChain(std::vector<MigrationStep> steps) : steps_(std::move(steps)) {
    for (std::size_t i = 0; i < steps_.size(); ++i) {
        const int expected = kSchemaVersion - static_cast<int>(steps_.size()) + static_cast<int>(i);
        if (steps_[i].from != expected || !steps_[i].apply) usable_ = false;
    }
}

MigrationChain MigrationChain::production() { return MigrationChain(); }

int MigrationChain::minReadableVersion() const {
    if (!usable_ || steps_.empty()) return kSchemaVersion;
    return steps_.front().from;
}

common::Result<QJsonObject> MigrationChain::migrate(const QJsonObject& json, int fromVersion) const {
    if (fromVersion == kSchemaVersion) return json;
    if (fromVersion < minReadableVersion() || fromVersion > kSchemaVersion) {
        return common::Error{kErrMigration, "no migration from schema " + std::to_string(fromVersion)};
    }
    QJsonObject cur = json;
    for (const MigrationStep& step : steps_) {
        if (step.from < fromVersion) continue;
        common::Result<QJsonObject> next = step.apply(cur);
        if (!next) {
            return common::Error{kErrMigration,
                                 "step " + std::to_string(step.from) + " failed: " + next.error().code + " " + next.error().message};
        }
        cur = next.value();
        cur.insert(QStringLiteral("schemaVersion"), step.from + 1);
    }
    return cur;
}

}  // namespace mithnah::config
