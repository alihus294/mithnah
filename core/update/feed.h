// The online feed: latest.json + latest.json.sig (64-byte raw Ed25519 signature of the exact latest.json bytes, same trusted keys as
// packages). Written by tools/update/mkupdate.py latest. Format 1:
//   {"format":1,"product":"mithnah","version":"1.4.0",
//    "packages":[{"kind":"full","url":"https://.../mithnah-1.4.0-full.mup","size":123,"sha512":"<128 hex>"},
//                {"kind":"delta","baseVersion":"1.3.2","url":"https://...","size":45,"sha512":"<128 hex>"}]}
// The download is checked against size + sha512 from the signed feed, then the package itself goes through every package.h check.
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <vector>

#include "common/result.h"
#include "mithnah/version.h"
#include "update/crypto.h"
#include "update/manifest.h"

namespace mithnah::update {

constexpr qint64 kMaxFeedBytes = 64 * 1024;  // L6 of docs/rebuild/UPDATE-PACKAGE-RULES.md
constexpr int kMaxFeedPackages = 16;          // L7

struct FeedPackage {
    PackageKind kind = PackageKind::Full;
    std::optional<Version> baseVersion;
    QString url;
    qint64 size = 0;
    QByteArray sha512;  ///< raw 64 bytes
};

struct Feed {
    Version version;
    std::vector<FeedPackage> packages;
};

/// Verifies the signature over `json` first (kNoTrustedKey / kBadSignature), then parses strictly (kBadFeed).
common::Result<Feed> parseSignedFeed(const QByteArray& json, const QByteArray& signature, const TrustedKeys& trusted);

enum class DeltaPolicy { PreferDelta, FullOnly };

/// The package to fetch for this install: nothing newer or the newest is marked bad -> errors::kNoPackage; a delta whose
/// baseVersion equals `installed` is preferred, otherwise the full package. After a delta failed with errors::kWrongBase (an installed
/// file differs from the release) call again with FullOnly, or the same delta would be chosen and refused for ever.
common::Result<FeedPackage> choosePackage(const Feed& feed, const Version& installed, const std::vector<Version>& badVersions,
                                          DeltaPolicy policy = DeltaPolicy::PreferDelta);

/// https only. Plain http is accepted only for a loopback host (127.0.0.1, localhost, [::1]) and only when allowLoopbackHttp is set
/// (tests against the local server). Anything else: errors::kUrlRefused.
common::Result<void> checkUrl(const QString& url, bool allowLoopbackHttp);

}  // namespace mithnah::update
