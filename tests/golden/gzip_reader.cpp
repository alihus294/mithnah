#include "gzip_reader.h"

#include <QFile>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mithnah::testing {

namespace {

constexpr int kMaxBits = 15;

// Canonical Huffman decoding table: count of codes per length and the symbols ordered by code.
struct Huffman {
    short count[kMaxBits + 1] = {};
    std::vector<short> symbol;
};

class Inflater {
public:
    Inflater(const unsigned char* in, std::size_t len) : in_(in), len_(len) {}

    bool run(std::vector<unsigned char>& out) {
        int last = 0;
        do {
            last = static_cast<int>(bits(1));
            const unsigned type = bits(2);
            if (failed_) return false;
            bool ok = false;
            if (type == 0) {
                ok = stored(out);
            } else if (type == 1) {
                ok = fixed(out);
            } else if (type == 2) {
                ok = dynamic(out);
            }
            if (!ok || failed_) return false;
        } while (!last);
        return true;
    }

    /// Bytes consumed so far, rounded up to a whole byte (the gzip trailer starts there).
    std::size_t consumed() const { return pos_; }

private:
    unsigned bits(int need) {
        std::uint64_t val = bitbuf_;
        while (bitcnt_ < need) {
            if (pos_ >= len_) {
                failed_ = true;
                return 0;
            }
            val |= static_cast<std::uint64_t>(in_[pos_++]) << bitcnt_;
            bitcnt_ += 8;
        }
        bitbuf_ = val >> need;
        bitcnt_ -= need;
        return static_cast<unsigned>(val & ((std::uint64_t{1} << need) - 1));
    }

    bool stored(std::vector<unsigned char>& out) {
        bitbuf_ = 0;
        bitcnt_ = 0;
        if (pos_ + 4 > len_) return false;
        const unsigned len = in_[pos_] | (in_[pos_ + 1] << 8);
        const unsigned nlen = in_[pos_ + 2] | (in_[pos_ + 3] << 8);
        pos_ += 4;
        if (len != (~nlen & 0xffffu)) return false;
        if (pos_ + len > len_) return false;
        out.insert(out.end(), in_ + pos_, in_ + pos_ + len);
        pos_ += len;
        return true;
    }

    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= kMaxBits; len++) {
            code |= static_cast<int>(bits(1));
            if (failed_) return -1;
            const int count = h.count[len];
            if (code - count < first) return h.symbol[static_cast<std::size_t>(index + (code - first))];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }

    // Returns 0 for a complete code, < 0 for an over-subscribed one, > 0 for an incomplete one.
    static int construct(Huffman& h, const short* length, int n) {
        for (int len = 0; len <= kMaxBits; len++) h.count[len] = 0;
        for (int s = 0; s < n; s++) h.count[length[s]]++;
        h.symbol.assign(static_cast<std::size_t>(n), 0);
        if (h.count[0] == n) return 0;
        int left = 1;
        for (int len = 1; len <= kMaxBits; len++) {
            left <<= 1;
            left -= h.count[len];
            if (left < 0) return left;
        }
        short offs[kMaxBits + 1];
        offs[1] = 0;
        for (int len = 1; len < kMaxBits; len++) offs[len + 1] = static_cast<short>(offs[len] + h.count[len]);
        for (int s = 0; s < n; s++) {
            if (length[s] != 0) h.symbol[static_cast<std::size_t>(offs[length[s]]++)] = static_cast<short>(s);
        }
        return left;
    }

    bool codes(std::vector<unsigned char>& out, const Huffman& lencode, const Huffman& distcode) {
        static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                         35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                         193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int symbol = decode(lencode);
            if (symbol < 0) return false;
            if (symbol < 256) {
                out.push_back(static_cast<unsigned char>(symbol));
            } else if (symbol == 256) {
                return true;
            } else {
                symbol -= 257;
                if (symbol >= 29) return false;
                const std::size_t len = static_cast<std::size_t>(lbase[symbol]) + bits(lext[symbol]);
                symbol = decode(distcode);
                if (symbol < 0 || symbol >= 30) return false;
                const std::size_t dist = static_cast<std::size_t>(dbase[symbol]) + bits(dext[symbol]);
                if (failed_ || dist > out.size()) return false;
                for (std::size_t i = 0; i < len; i++) out.push_back(out[out.size() - dist]);
            }
        }
    }

    bool fixed(std::vector<unsigned char>& out) {
        static Huffman lencode, distcode;
        static bool built = false;
        if (!built) {
            short lengths[288];
            int s = 0;
            for (; s < 144; s++) lengths[s] = 8;
            for (; s < 256; s++) lengths[s] = 9;
            for (; s < 280; s++) lengths[s] = 7;
            for (; s < 288; s++) lengths[s] = 8;
            construct(lencode, lengths, 288);
            for (s = 0; s < 30; s++) lengths[s] = 5;
            construct(distcode, lengths, 30);
            built = true;
        }
        return codes(out, lencode, distcode);
    }

    bool dynamic(std::vector<unsigned char>& out) {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        short lengths[286 + 30];
        const int nlen = static_cast<int>(bits(5)) + 257;
        const int ndist = static_cast<int>(bits(5)) + 1;
        const int ncode = static_cast<int>(bits(4)) + 4;
        if (failed_ || nlen > 286 || ndist > 30) return false;
        int index = 0;
        for (; index < ncode; index++) lengths[order[index]] = static_cast<short>(bits(3));
        for (; index < 19; index++) lengths[order[index]] = 0;
        Huffman lencode, distcode;
        if (failed_ || construct(lencode, lengths, 19) != 0) return false;
        index = 0;
        while (index < nlen + ndist) {
            int symbol = decode(lencode);
            if (symbol < 0) return false;
            if (symbol < 16) {
                lengths[index++] = static_cast<short>(symbol);
            } else {
                short len = 0;
                if (symbol == 16) {
                    if (index == 0) return false;
                    len = lengths[index - 1];
                    symbol = 3 + static_cast<int>(bits(2));
                } else if (symbol == 17) {
                    symbol = 3 + static_cast<int>(bits(3));
                } else {
                    symbol = 11 + static_cast<int>(bits(7));
                }
                if (failed_ || index + symbol > nlen + ndist) return false;
                while (symbol--) lengths[index++] = len;
            }
        }
        if (lengths[256] == 0) return false;
        int err = construct(lencode, lengths, nlen);
        if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1)) return false;
        err = construct(distcode, lengths + nlen, ndist);
        if (err < 0 || (err > 0 && ndist - distcode.count[0] != 1)) return false;
        return codes(out, lencode, distcode);
    }

    const unsigned char* in_;
    std::size_t len_;
    std::size_t pos_ = 0;
    std::uint64_t bitbuf_ = 0;
    int bitcnt_ = 0;
    bool failed_ = false;
};

std::uint32_t crc32(const unsigned char* p, std::size_t n) {
    static std::uint32_t table[256];
    static bool built = false;
    if (!built) {
        for (std::uint32_t i = 0; i < 256; i++) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        built = true;
    }
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::uint32_t le32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

}  // namespace

bool gunzip(const QByteArray& gz, QByteArray& out, QString& error) {
    const auto* p = reinterpret_cast<const unsigned char*>(gz.constData());
    const std::size_t n = static_cast<std::size_t>(gz.size());
    if (n < 18 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8) {
        error = QStringLiteral("not a gzip/deflate file");
        return false;
    }
    const unsigned flags = p[3];
    std::size_t pos = 10;
    if (flags & 4) {  // FEXTRA
        if (pos + 2 > n) return error = QStringLiteral("truncated FEXTRA"), false;
        pos += 2 + (p[pos] | (p[pos + 1] << 8));
    }
    for (unsigned bit : {8u, 16u}) {  // FNAME, FCOMMENT: zero-terminated
        if (flags & bit) {
            while (pos < n && p[pos] != 0) pos++;
            pos++;
        }
    }
    if (flags & 2) pos += 2;  // FHCRC
    if (pos >= n) return error = QStringLiteral("truncated gzip header"), false;

    std::vector<unsigned char> data;
    data.reserve(n * 8);
    Inflater inflater(p + pos, n - pos);
    if (!inflater.run(data)) return error = QStringLiteral("corrupt deflate stream"), false;
    const std::size_t trailer = pos + inflater.consumed();
    if (trailer + 8 != n) return error = QStringLiteral("unexpected bytes after the gzip member"), false;
    if (le32(p + trailer) != crc32(data.data(), data.size())) return error = QStringLiteral("CRC-32 mismatch"), false;
    if (le32(p + trailer + 4) != static_cast<std::uint32_t>(data.size())) return error = QStringLiteral("ISIZE mismatch"), false;
    out = QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()));
    return true;
}

bool gunzipFile(const QString& path, QByteArray& out, QString& error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("cannot open ") + path;
        return false;
    }
    return gunzip(f.readAll(), out, error);
}

}  // namespace mithnah::testing
