#include "integration/read_only_file_ops.h"

namespace mithnah::integration {

namespace {
common::Error refused() { return common::Error{storage::kErrIo, "another wall owns this data folder"}; }
}  // namespace

common::Result<std::unique_ptr<storage::WritableFile>> ReadOnlyFileOps::createTruncate(const QString&) { return refused(); }
common::Status ReadOnlyFileOps::replace(const QString&, const QString&) { return refused(); }
common::Status ReadOnlyFileOps::syncDir(const QString&) { return refused(); }
common::Status ReadOnlyFileOps::remove(const QString&) { return refused(); }

}  // namespace mithnah::integration
