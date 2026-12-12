// Minimal read-only zip access over QFile (Unicode paths on Windows), built on vendored miniz with MINIZ_NO_STDIO.
// detail-level helper of core/update; other modules should use package.h.
#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

#include <functional>
#include <memory>
#include <vector>

#include "common/result.h"

namespace mithnah::update {

constexpr qint64 kMaxZipBytes = 1024LL * 1024 * 1024;
constexpr unsigned kMaxZipEntries = 6000;

struct ZipEntry {
    int index = 0;
    QByteArray name;            ///< raw bytes as stored (UTF-8 for every name our tool writes)
    qint64 uncompressedSize = 0;
    qint64 compressedSize = 0;
    bool isDirectory = false;
    bool encrypted = false;
    bool supportedMethod = false;  ///< stored or deflate
};

class ZipReader {
public:
    ZipReader();
    ~ZipReader();
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    common::Result<void> open(const QString& path);
    const std::vector<ZipEntry>& entries() const { return entries_; }

    /// Whole entry into memory; refuses entries above maxBytes before inflating.
    common::Result<QByteArray> read(const ZipEntry& entry, qint64 maxBytes);
    /// Streams the inflated bytes to `sink` in chunks; stops (errors::kCancelled) when sink returns false. Inflates at most
    /// entry.uncompressedSize bytes and reports errors::kHashMismatch if the stream is longer or shorter (miniz also checks CRC-32).
    common::Result<void> stream(const ZipEntry& entry, const std::function<bool(const char*, size_t)>& sink);

    struct Impl;

private:
    std::unique_ptr<Impl> d_;
    std::vector<ZipEntry> entries_;
};

}  // namespace mithnah::update
