// Lazy reader of the content pack written by tools/content/pack.py (format: that file's docstring and tools/content/README.md).
//
//   32-byte header | deck blobs (ascending id) | index blob      all little-endian, blobs are qCompress() streams
//
// open reads the header and the index only (a few hundred KB for 560 decks); a deck is read, inflated and verified (SHA-256 against
// the index) when loadDeck()/loadRaw() asks for it. Nothing stays open between calls: a file is opened per read, so an update that
// renames the app folder is never blocked by this reader.
//
// The reader is TOTAL: a damaged, truncated, hostile or newer pack gives an error value (codes in pack_errors), never a crash, an
// out-of-range read or a huge allocation. In particular the 4-byte length prefix is compared with the index' rawSize and a cap
// before anything is inflated, and inflation writes into a buffer of exactly that size: a stream that goes on is cut off there.
//
// Checks at open: magic "MPCK", version 1, flags 0 (a non-zero flag is refused), header/index agreement, the index blob ends exactly at
// the end of the file, every record's blob lies inside [32, indexOffset), ids are plain [A-Za-z0-9-] (an id can never act as a path),
// no duplicate ids, and contentSha256 recomputes from the index's own (id, rawSha256) pairs.
// If the index says foldVersion != kFoldVersion (search.h) the stored titleFolded is not trusted: it is recomputed from title and
// subtitle with this program's fold.
//
// Main thread or one worker thread at a time; no shared mutable state except the read counter.
#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include "common/result.h"
#include "content/deck.h"

namespace mithnah::content {

namespace pack_errors {
inline constexpr const char kIo[] = "content.pack_io";                  ///< cannot open or read the file
inline constexpr const char kBadHeader[] = "content.pack_bad_header";    ///< magic, version, truncated header
inline constexpr const char kBadFlags[] = "content.pack_bad_flags";      ///< non-zero flags: written by a newer tool
inline constexpr const char kBadIndex[] = "content.pack_bad_index";      ///< index out of bounds, corrupt, wrong shape or inconsistent
inline constexpr const char kBadRecord[] = "content.pack_bad_record";    ///< a deck record is out of bounds, duplicated or malformed
inline constexpr const char kNotFound[] = "content.pack_not_found";      ///< no deck with that id
inline constexpr const char kBadDeck[] = "content.pack_bad_deck";        ///< a deck blob is corrupt or fails its checksum
}  // namespace pack_errors

inline constexpr int kPackHeaderSize = 32;
inline constexpr qint64 kMaxDeckRawBytes = 16LL * 1024 * 1024;     ///< largest deck we inflate (the biggest real deck is ~100 KB)
inline constexpr qint64 kMaxIndexRawBytes = 32LL * 1024 * 1024;
inline constexpr qint64 kMaxIndexBlobBytes = 32LL * 1024 * 1024;
inline constexpr int kMaxPackDecks = 100000;

/// One line of the pack index.
struct PackRecord {
    QString id;
    DeckKind kind = DeckKind::Dua;   ///< from `category`
    QString title;
    QString subtitle;
    QString titleFolded;             ///< foldForSearch(title + " " + subtitle)
    int slides = 0;                  ///< source slides (not pages)
    bool hidden = false;             ///< EFFECTIVE flag: never offered to the reader
    QString hiddenReason;            ///< "incomplete" | "missing-glyph" | "pending-quran-text-review" (empty when visible)
    bool reviewed = false;
    qint64 offset = 0;
    qint64 size = 0;                 ///< bytes of the compressed blob
    qint64 rawSize = 0;
    QString rawSha256;               ///< lowercase hex
};

class PackReader {
public:
    /// Reads the header and index of a pack file.
    static common::Result<PackReader> openFile(const QString& path);
    /// The same over bytes already in memory (tests, embedded resources).
    static common::Result<PackReader> fromBytes(const QByteArray& bytes);

    int foldVersion() const { return foldVersion_; }
    const QString& contentSha256() const { return contentSha256_; }
    /// All records in the order of the index (ascending id).
    const QVector<PackRecord>& records() const { return records_; }
    const PackRecord* find(const QString& id) const;

    /// The verbatim bytes of one deck file (inflated, length and SHA-256 verified).
    common::Result<QByteArray> loadRaw(const QString& id) const;
    /// The parsed deck. Its kind comes from the file's category and equals the index record's.
    common::Result<Deck> loadDeck(const QString& id) const;

    /// Bytes read from the pack since it was opened (header + index at open, then one blob per load): a test that proves laziness.
    qint64 bytesRead() const { return bytesRead_; }
    qint64 packSize() const { return packSize_; }

private:
    PackReader() = default;
    static common::Result<PackReader> parse(PackReader reader, qint64 size);
    common::Result<QByteArray> readAt(qint64 offset, qint64 size) const;  ///< reads exactly `size` bytes or fails

    QString path_;        ///< empty when the pack is in memory
    QByteArray memory_;
    qint64 packSize_ = 0;
    int foldVersion_ = 0;
    QString contentSha256_;
    QVector<PackRecord> records_;
    mutable qint64 bytesRead_ = 0;
};

}  // namespace mithnah::content
