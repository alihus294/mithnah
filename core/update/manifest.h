// The signed manifest of a .mup package (format 1). The manifest lists the COMPLETE target tree of app\ after the update, so the
// launcher can build app.new\ and verify every file, for full and delta packages alike.
//
//   {"format":1,"product":"mithnah","version":"1.4.0","kind":"full",
//    "files":[{"path":"mithnah.exe","size":123,"sha512":"<128 hex>","source":"package"}, ...]}
//   delta adds "baseVersion":"1.3.2" and files whose bytes are unchanged carry "source":"base" (copied from the installed app\,
//   whose current bytes must hash to the listed sha512, otherwise the package does not fit this install: errors::kWrongBase).
//
// Parsing is strict and total: unknown keys, wrong types, bad hex, unsafe or colliding paths, non-integral or out-of-range sizes and
// "source":"base" in a full package are all errors::kBadManifest / kBadPath. Only ever parse bytes whose signature already verified.
// tools/update/mkupdate.py writes the bytes (canonical JSON: sorted keys, no spaces, UTF-8).
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <vector>

#include "common/result.h"
#include "mithnah/version.h"

namespace mithnah::update {

/// Size limits L1-L5 of docs/rebuild/UPDATE-PACKAGE-RULES.md, the same in the launcher and the builder (DoS guards; the real app tree is 44 MB in 411 files).
constexpr qint64 kMaxManifestBytes = 4 * 1024 * 1024;
constexpr int kMaxFiles = 5000;
constexpr qint64 kMaxFileBytes = 256LL * 1024 * 1024;
constexpr qint64 kMaxTreeBytes = 1024LL * 1024 * 1024;
constexpr qint64 kMaxPackageBytes = 1024LL * 1024 * 1024;

constexpr const char* kProduct = "mithnah";
constexpr int kManifestFormat = 1;

enum class PackageKind { Full, Delta };
enum class FileSource { Package, Base };

struct ManifestFile {
    QString path;        ///< validated relative path ('/' separated), relative to app\ .
    qint64 size = 0;
    QByteArray sha512;   ///< raw 64 bytes
    FileSource source = FileSource::Package;
};

struct Manifest {
    Version version;
    PackageKind kind = PackageKind::Full;
    std::optional<Version> baseVersion;  ///< delta only
    std::vector<ManifestFile> files;     ///< in manifest order
};

common::Result<Manifest> parseManifest(const QByteArray& json);

const char* kindName(PackageKind kind);

}  // namespace mithnah::update
