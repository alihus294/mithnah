#include "content/pack_reader.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>

#include <algorithm>
#include <cstring>
#include <memory>

#include "content/search.h"
#include "miniz.h"

namespace mithnah::content {

namespace {

common::Error err(const char* code, const QString& message) { return common::Error{code, message.toStdString()}; }

quint16 le16(const char* p) {
    return static_cast<quint16>(static_cast<quint8>(p[0]) | (static_cast<quint8>(p[1]) << 8));
}
quint32 le32(const char* p) {
    return static_cast<quint32>(static_cast<quint8>(p[0])) | (static_cast<quint32>(static_cast<quint8>(p[1])) << 8) |
           (static_cast<quint32>(static_cast<quint8>(p[2])) << 16) | (static_cast<quint32>(static_cast<quint8>(p[3])) << 24);
}
quint64 le64(const char* p) { return static_cast<quint64>(le32(p)) | (static_cast<quint64>(le32(p + 4)) << 32); }
quint32 be32(const char* p) {
    return (static_cast<quint32>(static_cast<quint8>(p[0])) << 24) | (static_cast<quint32>(static_cast<quint8>(p[1])) << 16) |
           (static_cast<quint32>(static_cast<quint8>(p[2])) << 8) | static_cast<quint32>(static_cast<quint8>(p[3]));
}

/// Inflates a qCompress() blob (4-byte big-endian length, then a zlib stream) whose declared and real length must both be exactly
/// `expected` (and <= cap). Not qUncompress(): that takes the prefix as a hint only and doubles its buffer for as long as the stream
/// goes on (up to 2 GB), so a small hostile blob could exhaust the memory of the PC. Here the output buffer is `expected` bytes and
/// the inflater stops when it is full. The Adler-32 at the end of the stream is checked.
bool inflate(const QByteArray& blob, qint64 expected, qint64 cap, QByteArray* out) {
    if (blob.size() < 5 || expected < 0 || expected > cap) return false;
    if (static_cast<qint64>(be32(blob.constData())) != expected) return false;
    const std::size_t packed = static_cast<std::size_t>(blob.size() - 4);
    // Deflate expands at most 1032:1; a larger claim is a lie and gets no buffer.
    if (expected > static_cast<qint64>(packed) * 1032) return false;
    out->resize(static_cast<int>(std::max<qint64>(expected, 1)));  // never a null buffer, also for an empty stream
    auto state = std::make_unique<tinfl_decompressor>();  // ~11 KB: not on the stack
    tinfl_init(state.get());
    std::size_t in = packed;
    std::size_t produced = static_cast<std::size_t>(out->size());
    auto* const dst = reinterpret_cast<mz_uint8*>(out->data());
    const tinfl_status status =
        tinfl_decompress(state.get(), reinterpret_cast<const mz_uint8*>(blob.constData()) + 4, &in, dst, dst, &produced,
                         TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    if (status != TINFL_STATUS_DONE || static_cast<qint64>(produced) != expected) {
        out->clear();
        return false;
    }
    out->resize(static_cast<int>(expected));
    return true;
}

bool validId(const QString& id) {
    if (id.isEmpty() || id.size() > 80) return false;
    for (QChar c : id) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '-';
        if (!ok) return false;
    }
    return id.front() != QLatin1Char('-') && id.back() != QLatin1Char('-');
}

bool validHex64(const QString& s) {
    if (s.size() != 64) return false;
    for (QChar c : s) {
        const ushort u = c.unicode();
        if (!((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f'))) return false;
    }
    return true;
}

bool jsonInt(const QJsonValue& v, qint64 lo, qint64 hi, qint64* out) {
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (!(d >= static_cast<double>(lo) && d <= static_cast<double>(hi))) return false;
    const qint64 i = static_cast<qint64>(d);
    if (static_cast<double>(i) != d) return false;
    *out = i;
    return true;
}

}  // namespace

common::Result<QByteArray> PackReader::readAt(qint64 offset, qint64 size) const {
    if (offset < 0 || size < 0 || offset > packSize_ || size > packSize_ - offset) {
        return err(pack_errors::kIo, QStringLiteral("read outside the pack"));
    }
    QByteArray data;
    if (path_.isEmpty()) {
        data = memory_.mid(static_cast<int>(offset), static_cast<int>(size));
    } else {
        QFile f(path_);
        if (!f.open(QIODevice::ReadOnly) || !f.seek(offset)) return err(pack_errors::kIo, QStringLiteral("cannot open the pack"));
        data = f.read(size);
    }
    if (static_cast<qint64>(data.size()) != size) return err(pack_errors::kIo, QStringLiteral("short read"));
    bytesRead_ += size;
    return data;
}

common::Result<PackReader> PackReader::openFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return err(pack_errors::kIo, QStringLiteral("cannot open ") + path);
    const qint64 size = f.size();
    f.close();
    PackReader r;
    r.path_ = path;
    return parse(std::move(r), size);
}

common::Result<PackReader> PackReader::fromBytes(const QByteArray& bytes) {
    PackReader r;
    r.memory_ = bytes;
    return parse(std::move(r), bytes.size());
}

common::Result<PackReader> PackReader::parse(PackReader r, qint64 size) {
    r.packSize_ = size;
    if (size < kPackHeaderSize) return err(pack_errors::kBadHeader, QStringLiteral("shorter than the header"));
    common::Result<QByteArray> hdr = r.readAt(0, kPackHeaderSize);
    if (!hdr.ok()) return hdr.error();
    const char* h = hdr.value().constData();
    if (std::memcmp(h, "MPCK", 4) != 0) return err(pack_errors::kBadHeader, QStringLiteral("bad magic"));
    if (le16(h + 4) != 1) return err(pack_errors::kBadHeader, QStringLiteral("unsupported pack version"));
    if (le16(h + 6) != 0) return err(pack_errors::kBadFlags, QStringLiteral("unknown pack flags"));
    const quint32 count = le32(h + 8);
    const quint64 indexOffset = le64(h + 16);
    const quint64 indexSize = le64(h + 24);
    if (count > static_cast<quint32>(kMaxPackDecks)) return err(pack_errors::kBadIndex, QStringLiteral("deck count"));
    if (indexSize < 5 || indexSize > static_cast<quint64>(kMaxIndexBlobBytes) || indexOffset < kPackHeaderSize ||
        indexOffset > static_cast<quint64>(size) || indexSize > static_cast<quint64>(size) - indexOffset ||
        indexOffset + indexSize != static_cast<quint64>(size)) {
        return err(pack_errors::kBadIndex, QStringLiteral("index outside the file"));
    }

    common::Result<QByteArray> blob = r.readAt(static_cast<qint64>(indexOffset), static_cast<qint64>(indexSize));
    if (!blob.ok()) return blob.error();
    // The index' own length prefix is unverifiable against anything else: the cap is the guard.
    const qint64 declared = blob.value().size() >= 4 ? static_cast<qint64>(be32(blob.value().constData())) : -1;
    QByteArray json;
    if (!inflate(blob.value(), declared, kMaxIndexRawBytes, &json)) {
        return err(pack_errors::kBadIndex, QStringLiteral("index blob does not inflate"));
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return err(pack_errors::kBadIndex, QStringLiteral("index is not JSON"));
    const QJsonObject idx = doc.object();
    qint64 fmt = 0, flags = 0, foldV = 0;
    if (!jsonInt(idx.value(QLatin1String("format")), 0, 1000, &fmt) || fmt != 1 ||
        !jsonInt(idx.value(QLatin1String("flags")), 0, 65535, &flags) || flags != 0 ||
        !jsonInt(idx.value(QLatin1String("foldVersion")), 0, 1000, &foldV)) {
        return err(pack_errors::kBadIndex, QStringLiteral("index format, flags or foldVersion"));
    }
    const QString contentSha = idx.value(QLatin1String("contentSha256")).toString();
    const QJsonValue decksV = idx.value(QLatin1String("decks"));
    if (!validHex64(contentSha) || !decksV.isArray()) return err(pack_errors::kBadIndex, QStringLiteral("index shape"));
    const QJsonArray decks = decksV.toArray();
    if (static_cast<quint32>(decks.size()) != count) return err(pack_errors::kBadIndex, QStringLiteral("header/index count mismatch"));

    r.foldVersion_ = static_cast<int>(foldV);
    r.contentSha256_ = contentSha;
    r.records_.reserve(decks.size());
    QSet<QString> seen;
    for (const QJsonValue& dv : decks) {
        if (!dv.isObject()) return err(pack_errors::kBadRecord, QStringLiteral("record is not an object"));
        const QJsonObject o = dv.toObject();
        PackRecord rec;
        rec.id = o.value(QLatin1String("id")).toString();
        const std::optional<DeckKind> kind = parseDeckKind(o.value(QLatin1String("category")).toString());
        const QJsonValue title = o.value(QLatin1String("title"));
        const QJsonValue subtitle = o.value(QLatin1String("subtitle"));
        const QJsonValue hidden = o.value(QLatin1String("hidden"));
        const QJsonValue reviewed = o.value(QLatin1String("reviewed"));
        qint64 slides = 0;
        if (!validId(rec.id) || !kind || *kind == DeckKind::Tasbih || *kind == DeckKind::Custom || !title.isString() ||
            (!subtitle.isUndefined() && !subtitle.isString()) || !hidden.isBool() || !reviewed.isBool() ||
            !jsonInt(o.value(QLatin1String("slides")), 0, 10000000, &slides) ||
            !jsonInt(o.value(QLatin1String("offset")), 0, size, &rec.offset) ||
            !jsonInt(o.value(QLatin1String("size")), 0, size, &rec.size) ||
            !jsonInt(o.value(QLatin1String("rawSize")), 0, kMaxDeckRawBytes, &rec.rawSize) ||
            !validHex64(o.value(QLatin1String("rawSha256")).toString())) {
            return err(pack_errors::kBadRecord, QStringLiteral("malformed record ") + rec.id.left(40));
        }
        const bool duplicate = seen.contains(rec.id);
        seen.insert(rec.id);
        if (duplicate || rec.offset < kPackHeaderSize || rec.size < 5 ||
            rec.offset > static_cast<qint64>(indexOffset) || rec.size > static_cast<qint64>(indexOffset) - rec.offset) {
            return err(pack_errors::kBadRecord, QStringLiteral("duplicate id or blob outside the deck area: ") + rec.id);
        }
        rec.kind = *kind;
        rec.title = title.toString();
        rec.subtitle = subtitle.toString();
        rec.slides = static_cast<int>(slides);
        rec.hidden = hidden.toBool();
        rec.hiddenReason = o.value(QLatin1String("hiddenReason")).toString();
        rec.reviewed = reviewed.toBool();
        rec.rawSha256 = o.value(QLatin1String("rawSha256")).toString();
        if (r.foldVersion_ == kFoldVersion && o.value(QLatin1String("titleFolded")).isString()) {
            rec.titleFolded = o.value(QLatin1String("titleFolded")).toString();
        } else {
            rec.titleFolded = foldForSearch(rec.title + QLatin1Char(' ') + rec.subtitle);
        }
        r.records_.append(rec);
    }

    // contentSha256 = SHA-256 over "<id>\n<rawSha256>\n" per deck in id order: checkable from the index alone.
    QVector<const PackRecord*> byId;
    byId.reserve(r.records_.size());
    for (const PackRecord& rec : r.records_) byId.append(&rec);
    std::sort(byId.begin(), byId.end(), [](const PackRecord* a, const PackRecord* b) { return a->id < b->id; });
    QCryptographicHash sha(QCryptographicHash::Sha256);
    for (const PackRecord* rec : byId) {
        sha.addData((rec->id + QLatin1Char('\n') + rec->rawSha256 + QLatin1Char('\n')).toUtf8());
    }
    if (QString::fromLatin1(sha.result().toHex()) != contentSha) {
        return err(pack_errors::kBadIndex, QStringLiteral("contentSha256 does not match the index"));
    }
    return r;
}

const PackRecord* PackReader::find(const QString& id) const {
    for (const PackRecord& r : records_) {
        if (r.id == id) return &r;
    }
    return nullptr;
}

common::Result<QByteArray> PackReader::loadRaw(const QString& id) const {
    const PackRecord* rec = find(id);
    if (!rec) return err(pack_errors::kNotFound, QStringLiteral("no deck ") + id.left(80));
    common::Result<QByteArray> blob = readAt(rec->offset, rec->size);
    if (!blob.ok()) return blob.error();
    QByteArray raw;
    if (!inflate(blob.value(), rec->rawSize, kMaxDeckRawBytes, &raw)) {
        return err(pack_errors::kBadDeck, QStringLiteral("deck blob does not inflate: ") + id);
    }
    if (QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex()) != rec->rawSha256) {
        return err(pack_errors::kBadDeck, QStringLiteral("deck fails its checksum: ") + id);
    }
    return raw;
}

common::Result<Deck> PackReader::loadDeck(const QString& id) const {
    common::Result<QByteArray> raw = loadRaw(id);
    if (!raw.ok()) return raw.error();
    common::Result<Deck> deck = parseDeckJson(raw.value());
    if (!deck.ok()) return deck.error();
    const PackRecord* rec = find(id);
    if (deck.value().id != id || deck.value().kind != rec->kind) {
        return err(pack_errors::kBadDeck, QStringLiteral("deck content disagrees with its index record: ") + id);
    }
    return deck;
}

}  // namespace mithnah::content
