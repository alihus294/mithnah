#include "wall/wall_data.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>

namespace mithnah::wall {

QString resolveContentDir() {
    const QString env = qEnvironmentVariable("MITHNAH_CONTENT_DIR");
    if (!env.isEmpty()) return QDir::cleanPath(env);
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/content"));
}

WallData loadWallData(const QString& contentDir) {
    WallData out;
    if (contentDir.isEmpty()) {
        out.problems << QStringLiteral("content.no_dir");
        return out;
    }
    out.tzDir = contentDir + QStringLiteral("/tz");
    {
        QFile f(contentDir + QStringLiteral("/data/regions.json"));
        if (!f.open(QIODevice::ReadOnly)) {
            out.problems << QStringLiteral("regions.read_failed");
        } else {
            auto r = prayer::RegionTable::fromJson(f.readAll());
            if (r.ok()) out.regions = std::move(r.value());
            else out.problems << QString::fromStdString(r.error().code);
        }
    }
    {
        auto e = events::loadEvents(contentDir + QStringLiteral("/data/events.json"));
        if (e.ok()) out.events = std::move(e.value());
        else out.problems << QString::fromStdString(e.error().code);
    }
    return out;
}

}  // namespace mithnah::wall
