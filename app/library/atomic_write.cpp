#include "library/atomic_write.h"

#include <QFileInfo>

namespace mithnah::library {

common::Status writeFileAtomically(storage::FileOps& ops, const QString& path, const QByteArray& bytes) {
    const QString tmp = path + QStringLiteral(".tmp");
    auto step = [&](const common::Status& s) {
        if (!s.ok()) ops.remove(tmp);   // best effort: the old file is what counts
        return s;
    };
    auto file = ops.createTruncate(tmp);
    if (!file.ok()) return common::Status::failure(file.error().code, file.error().message);
    storage::WritableFile& f = *file.value();
    if (const common::Status s = step(f.write(bytes)); !s.ok()) return s;
    if (const common::Status s = step(f.flush()); !s.ok()) return s;
    if (const common::Status s = step(f.close()); !s.ok()) return s;
    if (const common::Status s = step(ops.replace(tmp, path)); !s.ok()) return s;
    ops.syncDir(QFileInfo(path).absolutePath());   // see the header: not reported
    return common::Status();
}

}  // namespace mithnah::library
