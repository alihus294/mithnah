// The file system for a wall that runs beside another one it could not get rid of (ruling 82): reads as usual, refuses every change. All
// stores write through FileOps, so none of them can undo what the other wall saves. The error is storage.io: no store retries it, the
// settings screen says that saving failed.
#pragma once

#include "storage/file_ops.h"

namespace mithnah::integration {

class ReadOnlyFileOps final : public storage::FileOps {
public:
    explicit ReadOnlyFileOps(storage::FileOps& real) : real_(real) {}

    common::Result<QByteArray> readAll(const QString& path) override { return real_.readAll(path); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& path) override;
    common::Status replace(const QString& from, const QString& to) override;
    common::Status syncDir(const QString& dir) override;
    common::Status remove(const QString& path) override;
    bool exists(const QString& path) override { return real_.exists(path); }
    common::Result<QStringList> listFiles(const QString& dir) override { return real_.listFiles(dir); }
    void pause(int ms) override { real_.pause(ms); }

private:
    storage::FileOps& real_;
};

}  // namespace mithnah::integration
