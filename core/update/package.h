// Verification of a .mup update package (DIRECTOR-VERDICT "Updates"). A .mup is a zip holding exactly:
//   mithnah-update.json   the manifest (manifest.h), canonical UTF-8 JSON
//   mithnah-update.sig    64-byte raw Ed25519 signature (RFC 8032) of the manifest bytes, by a trusted key
//   files/<path>          one entry per manifest file with "source":"package"; nothing else
//
// Order of checks (any failure denies, nothing is written outside `filesDir`):
//   1. zip structure: readable, no directories, no encryption, only stored/deflate, every entry name valid UTF-8 and either one of the
//      two fixed names or "files/" + a safe path (path_rules.h); no duplicate names, also case-insensitively;
//   2. signature entry present (kUnsigned), signature of the RAW manifest bytes verifies with a trusted key (kNoTrustedKey /
//      kBadSignature). The manifest is parsed only after this;
//   3. manifest parses (kBadManifest / kBadPath / kWrongProduct);
//   4. not marked bad (kBadVersion); strictly newer than the installed version (kNotNewer: a downgrade and a re-install of the same
//      version are both refused);
//   5. delta: baseVersion equals the installed version and every "base" file in the installed app\ has the listed size and SHA-512
//      (kWrongBase);
//   6. the payload entries are exactly the manifest's "package" files (kPackageMismatch);
//   7. each payload entry's declared size equals the manifest size (checked BEFORE inflating), and its inflated bytes have that size
//      and SHA-512 (kHashMismatch). miniz also checks CRC-32.
#pragma once

#include <QByteArray>
#include <QString>

#include <atomic>
#include <vector>

#include "common/result.h"
#include "mithnah/version.h"
#include "storage/file_ops.h"
#include "update/crypto.h"
#include "update/manifest.h"

namespace mithnah::update {

constexpr const char* kManifestEntry = "mithnah-update.json";
constexpr const char* kSignatureEntry = "mithnah-update.sig";
constexpr const char* kPayloadPrefix = "files/";

struct VerifyContext {
    TrustedKeys trusted;
    Version installed;
    /// The installed app\ directory; delta "base" files are hashed here. Empty: every delta is refused (kWrongBase).
    QString installedAppDir;
    /// Versions the launcher marked bad after a failed health check.
    std::vector<Version> badVersions;
    /// Optional; checked between chunks.
    const std::atomic<bool>* cancel = nullptr;
};

struct VerifiedPackage {
    Manifest manifest;
    QByteArray manifestBytes;  ///< exactly the signed bytes
    QByteArray signature;      ///< 64 bytes
    int keySlot = 0;           ///< which trusted key verified
};

/// Full verification, payload hashes included; writes nothing.
common::Result<VerifiedPackage> verifyPackage(const QString& mupPath, const VerifyContext& ctx);

/// Checks 1 to 6 only (the same code the full verification runs first, not a copy: ruling 855 Q10): structure, signature, manifest, version policy,
/// delta base files, payload entry set. The payload is NOT inflated, so check 7 (payload sizes and hashes) is not made: the caller compares files it
/// already has with the returned manifest (staging.h checkStaged). Writes nothing.
common::Result<VerifiedPackage> verifyManifestOnly(const QString& mupPath, const VerifyContext& ctx);

/// Full verification while writing each payload file to `filesDir`/<path> (directories created as needed; `filesDir` must exist and
/// should be empty). Each file is flushed to the disk before it is closed; the folders are the caller's business. On failure the files written so far stay in `filesDir`; the caller (staging.h) discards the directory.
common::Result<VerifiedPackage> verifyAndExtract(const QString& mupPath, const VerifyContext& ctx, const QString& filesDir,
                                                 storage::FileOps& files = storage::platformFileOps());

/// Streamed size + SHA-512 of a file on disk (used for delta base files and by staging).
struct FileDigest {
    qint64 size = 0;
    QByteArray sha512;
};
common::Result<FileDigest> digestFile(const QString& path, const std::atomic<bool>* cancel = nullptr);

}  // namespace mithnah::update
