#include "remote/server/web_assets.h"

#include <QDir>
#include <QFile>

namespace mithnah::remote {

namespace {

QByteArray contentTypeOf(const QString& name) {
    static const QHash<QString, QByteArray> kTypes = {
        {QStringLiteral("html"), "text/html; charset=utf-8"},
        {QStringLiteral("css"), "text/css; charset=utf-8"},
        {QStringLiteral("js"), "text/javascript; charset=utf-8"},
        {QStringLiteral("json"), "application/json; charset=utf-8"},
        {QStringLiteral("webmanifest"), "application/manifest+json; charset=utf-8"},
        {QStringLiteral("svg"), "image/svg+xml"},
        {QStringLiteral("png"), "image/png"},
        {QStringLiteral("ico"), "image/x-icon"},
        {QStringLiteral("woff2"), "font/woff2"},
    };
    return kTypes.value(name.section(QLatin1Char('.'), -1), "application/octet-stream");
}

}  // namespace
}  // namespace mithnah::remote

// Q_INIT_RESOURCE must be used outside every namespace: the library is static, so nothing else pulls the resource object in.
static void initRemoteResources() { Q_INIT_RESOURCE(mithnah_remote); }

namespace mithnah::remote {

void ensureRemoteResources() {
    static const bool done = [] {
        initRemoteResources();
        return true;
    }();
    Q_UNUSED(done)
}

WebAssets WebAssets::embedded() {
    ensureRemoteResources();
    WebAssets assets;
    const QDir dir(QStringLiteral(":/mithnah/remote/web"));
    const QStringList names = dir.entryList(QDir::Files);
    for (const QString& name : names) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) continue;
        const WebAsset asset{contentTypeOf(name), file.readAll()};
        assets.files_.insert('/' + name.toLatin1(), asset);
        if (name == QLatin1String("index.html")) assets.files_.insert("/", asset);
    }
    return assets;
}

}  // namespace mithnah::remote
