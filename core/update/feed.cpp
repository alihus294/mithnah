#include "update/feed.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QUrl>

#include <cmath>

#include "update/update_errors.h"

namespace mithnah::update {
namespace {

common::Error bad(const std::string& why) { return common::Error{errors::kBadFeed, why}; }

std::optional<Version> versionOf(const QJsonValue& v) {
    Version out;
    if (!v.isString() || !parseVersion(v.toString().toStdString(), &out)) return std::nullopt;
    return out;
}

bool keysWithin(const QJsonObject& o, std::initializer_list<const char*> allowed) {
    for (auto it = o.begin(); it != o.end(); ++it) {
        bool known = false;
        for (const char* k : allowed) known = known || it.key() == QLatin1String(k);
        if (!known) return false;
    }
    return true;
}

}  // namespace

common::Result<void> checkUrl(const QString& url, bool allowLoopbackHttp) {
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || u.host().isEmpty() || !u.userInfo().isEmpty()) return common::Error{errors::kUrlRefused, "malformed URL"};
    const QString scheme = u.scheme().toLower();
    if (scheme == QLatin1String("https")) return {};
    if (scheme == QLatin1String("http") && allowLoopbackHttp) {
        const QString host = u.host().toLower();
        if (host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost") || host == QLatin1String("::1")) return {};
    }
    return common::Error{errors::kUrlRefused, "only https URLs are allowed"};
}

common::Result<Feed> parseSignedFeed(const QByteArray& json, const QByteArray& signature, const TrustedKeys& trusted) {
    if (json.size() > kMaxFeedBytes) return common::Error{errors::kTooLarge, "feed too large"};
    auto sig = verifySignature(json, signature, trusted);
    if (!sig) return sig.error();
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return bad("feed is not a JSON object");
    const QJsonObject o = doc.object();
    if (!keysWithin(o, {"format", "product", "version", "packages"})) return bad("unknown feed key");
    if (!o.value(QStringLiteral("format")).isDouble() || o.value(QStringLiteral("format")).toDouble() != 1) return bad("bad format");
    if (o.value(QStringLiteral("product")) != QJsonValue(QLatin1String(kProduct))) return common::Error{errors::kWrongProduct, "feed product"};
    Feed feed;
    const auto v = versionOf(o.value(QStringLiteral("version")));
    if (!v) return bad("bad version");
    feed.version = *v;
    if (!o.value(QStringLiteral("packages")).isArray()) return bad("packages is not an array");
    const QJsonArray pkgs = o.value(QStringLiteral("packages")).toArray();
    if (pkgs.isEmpty() || pkgs.size() > kMaxFeedPackages) return bad("bad package count");
    for (const QJsonValue& pv : pkgs) {
        if (!pv.isObject()) return bad("package is not an object");
        const QJsonObject p = pv.toObject();
        if (!keysWithin(p, {"kind", "baseVersion", "url", "size", "sha512"})) return bad("unknown package key");
        FeedPackage fp;
        const QJsonValue kind = p.value(QStringLiteral("kind"));
        if (kind == QJsonValue(QStringLiteral("full"))) {
            fp.kind = PackageKind::Full;
            if (p.contains(QStringLiteral("baseVersion"))) return bad("full package with baseVersion");
        } else if (kind == QJsonValue(QStringLiteral("delta"))) {
            fp.kind = PackageKind::Delta;
            fp.baseVersion = versionOf(p.value(QStringLiteral("baseVersion")));
            if (!fp.baseVersion) return bad("delta without baseVersion");
        } else {
            return bad("bad kind");
        }
        if (!p.value(QStringLiteral("url")).isString()) return bad("bad url");
        fp.url = p.value(QStringLiteral("url")).toString();
        const double size = p.value(QStringLiteral("size")).toDouble(-1);
        if (!p.value(QStringLiteral("size")).isDouble() || !std::isfinite(size) || size <= 0 || size > static_cast<double>(kMaxPackageBytes) ||
            std::floor(size) != size) {
            return bad("bad size");
        }
        fp.size = static_cast<qint64>(size);
        const QString hex = p.value(QStringLiteral("sha512")).toString();
        if (hex.size() != 128 || QByteArray::fromHex(hex.toLatin1()).toHex() != hex.toLatin1()) return bad("bad sha512");
        fp.sha512 = QByteArray::fromHex(hex.toLatin1());
        feed.packages.push_back(fp);
    }
    return feed;
}

common::Result<FeedPackage> choosePackage(const Feed& feed, const Version& installed, const std::vector<Version>& badVersions,
                                          DeltaPolicy policy) {
    if (compareVersions(feed.version, installed) <= 0) return common::Error{errors::kNoPackage, "no newer version"};
    for (const Version& b : badVersions) {
        if (b == feed.version) return common::Error{errors::kNoPackage, "newest version is marked bad"};
    }
    const FeedPackage* full = nullptr;
    for (const FeedPackage& p : feed.packages) {
        if (policy == DeltaPolicy::PreferDelta && p.kind == PackageKind::Delta && p.baseVersion && *p.baseVersion == installed) return p;
        if (p.kind == PackageKind::Full && !full) full = &p;
    }
    if (!full) return common::Error{errors::kNoPackage, "no package fits this install"};
    return *full;
}

}  // namespace mithnah::update
