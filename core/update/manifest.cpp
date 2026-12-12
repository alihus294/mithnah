#include "update/manifest.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QHash>
#include <QSet>

#include <cmath>

#include "update/path_rules.h"
#include "update/update_errors.h"

namespace mithnah::update {
namespace {

common::Error bad(const std::string& why) { return common::Error{errors::kBadManifest, why}; }

bool onlyKeys(const QJsonObject& o, std::initializer_list<const char*> allowed) {
    for (auto it = o.begin(); it != o.end(); ++it) {
        bool known = false;
        for (const char* k : allowed) {
            if (it.key() == QLatin1String(k)) known = true;
        }
        if (!known) return false;
    }
    return true;
}

std::optional<Version> versionField(const QJsonValue& v) {
    if (!v.isString()) return std::nullopt;
    Version out;
    if (!parseVersion(v.toString().toStdString(), &out)) return std::nullopt;
    return out;
}

std::optional<QByteArray> hexDigest(const QJsonValue& v) {
    if (!v.isString()) return std::nullopt;
    const QString s = v.toString();
    if (s.size() != 128) return std::nullopt;
    for (const QChar c : s) {
        const bool ok = (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'));
        if (!ok) return std::nullopt;  // lowercase only: one spelling per digest
    }
    return QByteArray::fromHex(s.toLatin1());
}

std::optional<qint64> sizeField(const QJsonValue& v) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!std::isfinite(d) || d < 0 || d > static_cast<double>(kMaxFileBytes) || std::floor(d) != d) return std::nullopt;
    return static_cast<qint64>(d);
}

}  // namespace

const char* kindName(PackageKind kind) { return kind == PackageKind::Full ? "full" : "delta"; }

common::Result<Manifest> parseManifest(const QByteArray& json) {
    if (json.size() > kMaxManifestBytes) return common::Error{errors::kTooLarge, "manifest too large"};
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return bad("manifest is not a JSON object");
    const QJsonObject o = doc.object();
    if (!onlyKeys(o, {"format", "product", "version", "kind", "baseVersion", "files"})) return bad("unknown manifest key");
    if (!o.value(QStringLiteral("format")).isDouble() || o.value(QStringLiteral("format")).toDouble() != kManifestFormat) {
        return bad("unsupported manifest format");
    }
    if (o.value(QStringLiteral("product")).toString() != QLatin1String(kProduct) || !o.value(QStringLiteral("product")).isString()) {
        return common::Error{errors::kWrongProduct, "manifest product is not mithnah"};
    }
    Manifest m;
    const auto version = versionField(o.value(QStringLiteral("version")));
    if (!version) return bad("bad version");
    m.version = *version;

    const QJsonValue kind = o.value(QStringLiteral("kind"));
    if (kind == QJsonValue(QStringLiteral("full"))) {
        m.kind = PackageKind::Full;
        if (o.contains(QStringLiteral("baseVersion"))) return bad("full package has baseVersion");
    } else if (kind == QJsonValue(QStringLiteral("delta"))) {
        m.kind = PackageKind::Delta;
        const auto base = versionField(o.value(QStringLiteral("baseVersion")));
        if (!base) return bad("delta package without a valid baseVersion");
        if (compareVersions(*base, m.version) >= 0) return bad("delta baseVersion is not older than version");
        m.baseVersion = *base;
    } else {
        return bad("bad kind");
    }

    const QJsonValue filesValue = o.value(QStringLiteral("files"));
    if (!filesValue.isArray()) return bad("files is not an array");
    const QJsonArray files = filesValue.toArray();
    if (files.isEmpty()) return bad("no files");
    if (files.size() > kMaxFiles) return common::Error{errors::kTooLarge, "too many files"};
    QSet<QString> seen;
    qint64 total = 0;
    m.files.reserve(static_cast<size_t>(files.size()));
    for (const QJsonValue& fv : files) {
        if (!fv.isObject()) return bad("file entry is not an object");
        const QJsonObject f = fv.toObject();
        if (!onlyKeys(f, {"path", "size", "sha512", "source"})) return bad("unknown file key");
        if (!f.value(QStringLiteral("path")).isString()) return bad("path is not a string");
        ManifestFile mf;
        mf.path = f.value(QStringLiteral("path")).toString();
        auto pathOk = validatePackagePath(mf.path);
        if (!pathOk) return pathOk.error();
        const QString key = collisionKey(mf.path);
        if (seen.contains(key)) return common::Error{errors::kBadPath, "duplicate path (case-insensitive): " + mf.path.toStdString()};
        seen.insert(key);
        const auto size = sizeField(f.value(QStringLiteral("size")));
        if (!size) return bad("bad size for " + mf.path.toStdString());
        mf.size = *size;
        total += mf.size;
        if (total > kMaxTreeBytes) return common::Error{errors::kTooLarge, "tree too large"};
        const auto digest = hexDigest(f.value(QStringLiteral("sha512")));
        if (!digest) return bad("bad sha512 for " + mf.path.toStdString());
        mf.sha512 = *digest;
        const QJsonValue source = f.value(QStringLiteral("source"));
        if (source == QJsonValue(QStringLiteral("package"))) {
            mf.source = FileSource::Package;
        } else if (source == QJsonValue(QStringLiteral("base"))) {
            if (m.kind == PackageKind::Full) return bad("full package names a base file");
            mf.source = FileSource::Base;
        } else {
            return bad("bad source for " + mf.path.toStdString());
        }
        m.files.push_back(std::move(mf));
    }
    // A path may not be both a file and a directory of another file ("a" and "a/b"): app.new\ could not hold both.
    // Nor may one directory be spelled two ways ("Plugins/a", "plugins/b"): Windows makes one folder of them, so the launcher could never
    // verify the tree it built and the signed package would fail on every device.
    QHash<QString, QString> directories;  // collision key -> as spelled
    for (const ManifestFile& f : m.files) {
        for (int slash = f.path.indexOf(QLatin1Char('/')); slash > 0; slash = f.path.indexOf(QLatin1Char('/'), slash + 1)) {
            const QString exact = f.path.left(slash);
            const QString key = collisionKey(exact);
            if (seen.contains(key)) return common::Error{errors::kBadPath, "path is also a directory: " + exact.toStdString()};
            const auto it = directories.constFind(key);
            if (it == directories.constEnd()) directories.insert(key, exact);
            else if (it.value() != exact)
                return common::Error{errors::kBadPath, "two spellings of one directory: " + it.value().toStdString() + ", " + exact.toStdString()};
        }
    }
    return m;
}

}  // namespace mithnah::update
