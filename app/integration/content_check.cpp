#include "integration/content_check.h"

#include <QFile>
#include <QFileInfo>

#include "config/schema.h"
#include "content/deck_builder.h"
#include "content/library_index.h"
#include "time/zone.h"

namespace mithnah::integration {

namespace {

/// Exists, readable, and starts and ends like a JSON document: a file cut off by a full disk or a broken copy does not.
bool looksLikeJson(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() < 2) return false;
    const QByteArray head = f.read(64).trimmed();
    if (!head.startsWith('{') && !head.startsWith('[')) return false;
    if (!f.seek(qMax<qint64>(0, f.size() - 64))) return false;
    const QByteArray tail = f.read(64).trimmed();
    return tail.endsWith('}') || tail.endsWith(']');
}

}  // namespace

QStringList contentProblems(const QString& contentDir, const QString& zone) {
    QStringList out;
    // the same list as the app/content/data entries of tools/ci/stage-required.txt (test_int_content_check holds the two together)
    for (const char* name : {"regions.json", "events.json", "cities.json", "marjas.json", "display-order.json", "aliases.json", "countries-ar.json",
                             "tasbih.json", "auto-content.json"}) {
        if (!looksLikeJson(contentDir + QStringLiteral("/data/") + QLatin1String(name))) out << QStringLiteral("data.missing:") + QLatin1String(name);
    }
    const QString tz = contentDir + QStringLiteral("/tz");
    if (!looksLikeJson(tz + QStringLiteral("/manifest.json"))) out << QStringLiteral("tz.manifest_missing");
    const QString known = !zone.isEmpty() && QFileInfo(tz + QLatin1Char('/') + zone).isFile() ? zone : config::defaultConfig().zone;
    if (!time::loadZone(tz, known).ok()) out << QStringLiteral("tz.zone_unreadable");
    return out;
}

QStringList packProblems(const QStringList& libraryProblems) {
    QStringList out;
    for (const QString& p : libraryProblems) {
        if (p.startsWith(QLatin1String("content.pack_")) || p == QLatin1String(content::library_errors::kBadData) ||
            p == QLatin1String(content::tasbih_errors::kBad))
            out << p;
    }
    return out;
}

}  // namespace mithnah::integration
