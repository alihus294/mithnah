#include "library/content_paths.h"

#include <QCoreApplication>
#include <QDir>

namespace mithnah::library {

ContentPaths defaultContentPaths() {
    ContentPaths p;
    const QString env = qEnvironmentVariable("MITHNAH_CONTENT_DIR");
    p.dir = !env.isEmpty() ? QDir::cleanPath(env) : QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/content"));
    return p;
}

}  // namespace mithnah::library
