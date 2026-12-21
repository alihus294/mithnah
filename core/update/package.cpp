#include "update/package.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <memory>
#include <utility>

#include "update/path_rules.h"
#include "update/update_errors.h"
#include "update/zip_reader.h"

namespace mithnah::update {
namespace {

bool cancelled(const std::atomic<bool>* cancel) { return cancel && cancel->load(); }

/// What checks 1 to 6 found: the verified manifest and, for check 7, the payload entries by manifest path (they point into the open zip).
struct FirstSix {
    VerifiedPackage verified;
    QHash<QString, const ZipEntry*> payload;
};

/// Checks 1 to 6 of package.h on an open zip. The ONE place they are written: the full verification (run) and verifyManifestOnly both call it
/// (ruling 855 Q10).
common::Result<FirstSix> checksOneToSix(ZipReader& zip, const VerifyContext& ctx) {
    // 1. Structure and names.
    const ZipEntry* manifestEntry = nullptr;
    const ZipEntry* signatureEntry = nullptr;
    QHash<QString, const ZipEntry*> payload;  // manifest path -> entry
    QSet<QString> folded;
    for (const ZipEntry& e : zip.entries()) {
        const QString name = QString::fromUtf8(e.name);
        if (name.toUtf8() != e.name) return common::Error{errors::kBadPath, "zip entry name is not valid UTF-8"};
        if (e.isDirectory) return common::Error{errors::kPackageMismatch, "directory entry in package: " + name.toStdString()};
        if (e.encrypted || !e.supportedMethod) return common::Error{errors::kNotAPackage, "unsupported zip entry: " + name.toStdString()};
        const QString key = collisionKey(name);
        if (folded.contains(key)) return common::Error{errors::kPackageMismatch, "duplicate zip entry: " + name.toStdString()};
        folded.insert(key);
        if (name == QLatin1String(kManifestEntry)) {
            manifestEntry = &e;
        } else if (name == QLatin1String(kSignatureEntry)) {
            signatureEntry = &e;
        } else if (name.startsWith(QLatin1String(kPayloadPrefix))) {
            const int prefix = static_cast<int>(qstrlen(kPayloadPrefix));
            auto ok = validatePackagePathUtf8(e.name.mid(prefix));
            if (!ok) return ok.error();
            payload.insert(name.mid(prefix), &e);
        } else {
            // Also catches "../x", "/x", "C:/x", "a\\b" outside files/: unknown entries are never tolerated.
            auto ok = validatePackagePathUtf8(e.name);
            if (!ok) return ok.error();
            return common::Error{errors::kPackageMismatch, "unexpected zip entry: " + name.toStdString()};
        }
    }
    if (!manifestEntry) return common::Error{errors::kNotAPackage, "no manifest in package"};
    if (!signatureEntry) return common::Error{errors::kUnsigned, "package is not signed"};

    // 2. Signature over the raw manifest bytes, before parsing them.
    auto manifestBytes = zip.read(*manifestEntry, kMaxManifestBytes);
    if (!manifestBytes) return manifestBytes.error();
    auto signature = zip.read(*signatureEntry, 1024);
    if (!signature) return signature.error();
    auto slot = verifySignature(manifestBytes.value(), signature.value(), ctx.trusted);
    if (!slot) return slot.error();

    // 3. Manifest.
    auto parsed = parseManifest(manifestBytes.value());
    if (!parsed) return parsed.error();
    const Manifest& m = parsed.value();

    // 4. Version policy.
    for (const Version& bad : ctx.badVersions) {
        if (bad == m.version) return common::Error{errors::kBadVersion, "version was marked bad: " + versionToString(m.version)};
    }
    if (compareVersions(m.version, ctx.installed) <= 0) {
        return common::Error{errors::kNotNewer,
                             "package " + versionToString(m.version) + " is not newer than installed " + versionToString(ctx.installed)};
    }

    // 5. Delta base.
    if (m.kind == PackageKind::Delta) {
        if (!m.baseVersion || *m.baseVersion != ctx.installed) {
            return common::Error{errors::kWrongBase, "delta is for base " + versionToString(m.baseVersion.value_or(Version{})) +
                                                         ", installed is " + versionToString(ctx.installed)};
        }
        if (ctx.installedAppDir.isEmpty()) return common::Error{errors::kWrongBase, "no installed app directory to check the base"};
        for (const ManifestFile& f : m.files) {
            if (f.source != FileSource::Base) continue;
            if (cancelled(ctx.cancel)) return common::Error{errors::kCancelled, "cancelled"};
            auto d = digestFile(ctx.installedAppDir + QLatin1Char('/') + f.path, ctx.cancel);
            if (!d) {
                if (d.error().code == errors::kCancelled) return d.error();
                return common::Error{errors::kWrongBase, "base file missing: " + f.path.toStdString()};
            }
            if (d.value().size != f.size || !equalDigests(d.value().sha512, f.sha512)) {
                return common::Error{errors::kWrongBase, "base file differs: " + f.path.toStdString()};
            }
        }
    }

    // 6. Payload set equals the manifest's package files.
    int expected = 0;
    for (const ManifestFile& f : m.files) {
        if (f.source != FileSource::Package) continue;
        ++expected;
        if (!payload.contains(f.path)) return common::Error{errors::kPackageMismatch, "payload missing: " + f.path.toStdString()};
    }
    if (payload.size() != expected) return common::Error{errors::kPackageMismatch, "package holds files the manifest does not list"};

    FirstSix out;
    out.verified.manifest = m;
    out.verified.manifestBytes = manifestBytes.value();
    out.verified.signature = signature.value();
    out.verified.keySlot = slot.value();
    out.payload = payload;
    return out;
}

common::Result<VerifiedPackage> run(const QString& mupPath, const VerifyContext& ctx, const QString* filesDir, storage::FileOps* files) {
    ZipReader zip;
    auto opened = zip.open(mupPath);
    if (!opened) return opened.error();
    auto first = checksOneToSix(zip, ctx);
    if (!first) return first.error();
    const Manifest& m = first.value().verified.manifest;
    const QHash<QString, const ZipEntry*>& payload = first.value().payload;

    // 7. Payload sizes and hashes.
    for (const ManifestFile& f : m.files) {
        if (f.source != FileSource::Package) continue;
        const ZipEntry& e = *payload.value(f.path);
        if (e.uncompressedSize != f.size) return common::Error{errors::kHashMismatch, "size differs: " + f.path.toStdString()};
        QCryptographicHash hash(QCryptographicHash::Sha512);
        std::unique_ptr<storage::WritableFile> out;
        if (filesDir) {
            const QString target = *filesDir + QLatin1Char('/') + f.path;
            if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
                return common::Error{errors::kIo, "cannot create directory for " + f.path.toStdString()};
            }
            if (files->exists(target)) return common::Error{errors::kIo, "already there: " + target.toStdString()};
            auto created = files->createTruncate(target);
            if (!created) return common::Error{errors::kIo, "cannot create " + target.toStdString() + ": " + created.error().message};
            out = std::move(created.value());
        }
        common::Status written;
        auto streamed = zip.stream(e, [&](const char* p, size_t n) {
            if (cancelled(ctx.cancel)) return false;
            hash.addData(p, static_cast<int>(n));
            if (out) written = out->write(QByteArray::fromRawData(p, static_cast<int>(n)));
            return written.ok();
        });
        if (out && streamed && written) written = out->flush();  // to the disk: staging\ is published by a rename, and that may reach it first
        if (out && written) written = out->close();
        if (!written) return common::Error{errors::kIo, "write failed: " + f.path.toStdString() + ": " + written.error().message};
        if (!streamed) return streamed.error();
        if (!equalDigests(hash.result(), f.sha512)) return common::Error{errors::kHashMismatch, "SHA-512 differs: " + f.path.toStdString()};
    }

    return first.value().verified;
}

}  // namespace

common::Result<VerifiedPackage> verifyPackage(const QString& mupPath, const VerifyContext& ctx) { return run(mupPath, ctx, nullptr, nullptr); }

common::Result<VerifiedPackage> verifyManifestOnly(const QString& mupPath, const VerifyContext& ctx) {
    ZipReader zip;
    auto opened = zip.open(mupPath);
    if (!opened) return opened.error();
    auto first = checksOneToSix(zip, ctx);
    if (!first) return first.error();
    return first.value().verified;
}

common::Result<VerifiedPackage> verifyAndExtract(const QString& mupPath, const VerifyContext& ctx, const QString& filesDir, storage::FileOps& files) {
    return run(mupPath, ctx, &filesDir, &files);
}

common::Result<FileDigest> digestFile(const QString& path, const std::atomic<bool>* cancel) {
    QFile f(path);
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly)) return common::Error{errors::kOpenFailed, "cannot read " + path.toStdString()};
    QCryptographicHash hash(QCryptographicHash::Sha512);
    FileDigest d;
    char buf[64 * 1024];
    for (;;) {
        if (cancelled(cancel)) return common::Error{errors::kCancelled, "cancelled"};
        const qint64 got = f.read(buf, sizeof(buf));
        if (got < 0) return common::Error{errors::kOpenFailed, "read error " + path.toStdString()};
        if (got == 0) break;
        hash.addData(buf, static_cast<int>(got));
        d.size += got;
    }
    d.sha512 = hash.result();
    return d;
}

}  // namespace mithnah::update
