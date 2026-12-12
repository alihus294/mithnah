#include "update/zip_reader.h"

#include <cstring>

#include "update/update_errors.h"

#include "miniz.h"

namespace mithnah::update {

struct ZipReader::Impl {
    QFile file;
    mz_zip_archive zip;
    bool open = false;

    Impl() { std::memset(&zip, 0, sizeof(zip)); }
    ~Impl() {
        if (open) mz_zip_reader_end(&zip);
    }

    static size_t readAt(void* opaque, mz_uint64 offset, void* buf, size_t n) {
        auto* self = static_cast<Impl*>(opaque);
        if (offset > static_cast<mz_uint64>(self->file.size())) return 0;
        if (!self->file.seek(static_cast<qint64>(offset))) return 0;
        const qint64 got = self->file.read(static_cast<char*>(buf), static_cast<qint64>(n));
        return got < 0 ? 0 : static_cast<size_t>(got);
    }
};

ZipReader::ZipReader() : d_(new Impl) {}
ZipReader::~ZipReader() = default;

common::Result<void> ZipReader::open(const QString& path) {
    d_->file.setFileName(path);
    if (!d_->file.open(QIODevice::ReadOnly)) {
        return common::Error{errors::kOpenFailed, "cannot open package: " + path.toStdString()};
    }
    const qint64 size = d_->file.size();
    if (size > kMaxZipBytes) return common::Error{errors::kTooLarge, "package file too large"};
    d_->zip.m_pRead = &Impl::readAt;
    d_->zip.m_pIO_opaque = d_.get();
    if (!mz_zip_reader_init(&d_->zip, static_cast<mz_uint64>(size), 0)) {
        return common::Error{errors::kNotAPackage, "not a readable zip archive"};
    }
    d_->open = true;
    const mz_uint count = mz_zip_reader_get_num_files(&d_->zip);
    if (count > kMaxZipEntries) return common::Error{errors::kTooLarge, "too many zip entries"};
    entries_.clear();
    entries_.reserve(count);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&d_->zip, i, &st)) return common::Error{errors::kNotAPackage, "unreadable zip entry"};
        char name[4096];
        const mz_uint n = mz_zip_reader_get_filename(&d_->zip, i, name, sizeof(name));
        if (n == 0 || n >= sizeof(name)) return common::Error{errors::kBadPath, "zip entry name missing or too long"};
        ZipEntry e;
        e.index = static_cast<int>(i);
        e.name = QByteArray(name, static_cast<int>(n - 1));
        e.uncompressedSize = static_cast<qint64>(st.m_uncomp_size);
        e.compressedSize = static_cast<qint64>(st.m_comp_size);
        e.isDirectory = st.m_is_directory != 0;
        e.encrypted = st.m_is_encrypted != 0;
        e.supportedMethod = st.m_is_supported != 0 && (st.m_method == 0 || st.m_method == MZ_DEFLATED);
        entries_.push_back(e);
    }
    return {};
}

common::Result<QByteArray> ZipReader::read(const ZipEntry& entry, qint64 maxBytes) {
    if (entry.uncompressedSize > maxBytes) return common::Error{errors::kTooLarge, "zip entry too large: " + entry.name.toStdString()};
    QByteArray out;
    out.reserve(static_cast<int>(entry.uncompressedSize));
    auto r = stream(entry, [&out](const char* p, size_t n) {
        out.append(p, static_cast<int>(n));
        return true;
    });
    if (!r) return r.error();
    return out;
}

common::Result<void> ZipReader::stream(const ZipEntry& entry, const std::function<bool(const char*, size_t)>& sink) {
    if (!d_->open) return common::Error{errors::kNotAPackage, "zip not open"};
    if (entry.encrypted || !entry.supportedMethod || entry.isDirectory) {
        return common::Error{errors::kNotAPackage, "unsupported zip entry: " + entry.name.toStdString()};
    }
    mz_zip_reader_extract_iter_state* it = mz_zip_reader_extract_iter_new(&d_->zip, static_cast<mz_uint>(entry.index), 0);
    if (!it) return common::Error{errors::kNotAPackage, "cannot read zip entry: " + entry.name.toStdString()};
    char buf[64 * 1024];
    qint64 total = 0;
    bool cancelled = false;
    for (;;) {
        const size_t got = mz_zip_reader_extract_iter_read(it, buf, sizeof(buf));
        if (got == 0) break;
        total += static_cast<qint64>(got);
        if (total > entry.uncompressedSize) break;
        if (!sink(buf, got)) {
            cancelled = true;
            break;
        }
    }
    const bool streamOk = mz_zip_reader_extract_iter_free(it) != 0;  // false on inflate error or CRC-32 mismatch
    if (cancelled) return common::Error{errors::kCancelled, "cancelled"};
    if (!streamOk || total != entry.uncompressedSize) {
        return common::Error{errors::kHashMismatch, "zip entry data corrupt: " + entry.name.toStdString()};
    }
    return {};
}

}  // namespace mithnah::update
