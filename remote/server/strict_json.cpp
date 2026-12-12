#include "remote/server/strict_json.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

#include <vector>

namespace mithnah::remote {

namespace {

constexpr char kSyntax[] = "syntax";
constexpr char kDuplicate[] = "duplicate name";
constexpr char kSurrogate[] = "lone surrogate";
constexpr char kUtf8[] = "not well-formed UTF-8";

struct Frame {
    bool isObject = false;
    QJsonObject object;
    QJsonArray array;
    QSet<QString> names;
    QString name;  // object: the member whose value is being read
};

class Parser {
public:
    Parser(const QString& text, int maxDepth) : s_(text), maxDepth_(maxDepth) {}

    StrictJson run() {
        StrictJson out;
        out.ok = parse(out.value);
        out.tooDeep = tooDeep_;
        out.error = error_;
        return out;
    }

private:
    bool fail(const char* why) {
        error_ = why;
        return false;
    }
    bool atEnd() const { return pos_ >= s_.size(); }
    ushort peek() const { return atEnd() ? ushort(0) : s_.at(pos_).unicode(); }
    void skipSpace() {
        while (!atEnd()) {
            const ushort c = peek();
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') return;
            ++pos_;
        }
    }
    bool take(char c) {
        if (atEnd() || peek() != static_cast<ushort>(c)) return false;
        ++pos_;
        return true;
    }
    bool word(const char* w) {
        for (const char* p = w; *p; ++p) {
            if (!take(*p)) return fail(kSyntax);
        }
        return true;
    }

    bool hex4(ushort& out) {
        out = 0;
        for (int i = 0; i < 4; ++i) {
            if (atEnd()) return fail(kSyntax);
            const ushort c = s_.at(pos_++).unicode();
            int d = -1;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            if (d < 0) return fail(kSyntax);
            out = static_cast<ushort>(out * 16 + d);
        }
        return true;
    }

    /// The opening quote is already taken.
    bool string(QString& out) {
        out.clear();
        bool high = false;  // the last unit was a high surrogate that still needs its low half
        while (true) {
            if (atEnd()) return fail(kSyntax);
            ushort c = s_.at(pos_++).unicode();
            if (c == '"') break;
            if (c < 0x20) return fail(kSyntax);
            if (c == '\\') {
                if (atEnd()) return fail(kSyntax);
                const ushort e = s_.at(pos_++).unicode();
                switch (e) {
                    case '"': c = '"'; break;
                    case '\\': c = '\\'; break;
                    case '/': c = '/'; break;
                    case 'b': c = 0x08; break;
                    case 'f': c = 0x0C; break;
                    case 'n': c = 0x0A; break;
                    case 'r': c = 0x0D; break;
                    case 't': c = 0x09; break;
                    case 'u':
                        if (!hex4(c)) return false;
                        break;
                    default: return fail(kSyntax);
                }
            }
            if (QChar::isLowSurrogate(c) != high) return fail(kSurrogate);
            high = QChar::isHighSurrogate(c);
            out.append(QChar(c));
        }
        return high ? fail(kSurrogate) : true;
    }

    bool isDigit() const { return !atEnd() && peek() >= '0' && peek() <= '9'; }
    bool digits() {
        if (!isDigit()) return fail(kSyntax);
        while (isDigit()) ++pos_;
        return true;
    }
    bool number(QJsonValue& out) {
        const int start = pos_;
        take('-');
        if (!take('0') && !digits()) return fail(kSyntax);
        if (take('.') && !digits()) return false;
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digits()) return false;
        }
        // The grammar is checked above; the conversion's own flag only reports overflow (infinity) and underflow (0), which is what a
        // browser's JSON.parse gives too.
        out = QJsonValue(s_.mid(start, pos_ - start).toLatin1().toDouble());
        return true;
    }

    /// A value that is not a container.
    bool scalar(QJsonValue& out) {
        const ushort c = peek();
        if (c == '"') {
            ++pos_;
            QString text;
            if (!string(text)) return false;
            out = QJsonValue(text);
            return true;
        }
        if (c == 't') { out = QJsonValue(true); return word("true"); }
        if (c == 'f') { out = QJsonValue(false); return word("false"); }
        if (c == 'n') { out = QJsonValue(QJsonValue::Null); return word("null"); }
        return number(out);
    }

    /// `"name" :` of the next member; records the name and refuses a repeated one.
    bool memberName(Frame& f) {
        skipSpace();
        if (!take('"')) return fail(kSyntax);
        if (!string(f.name)) return false;
        if (f.names.contains(f.name)) return fail(kDuplicate);
        f.names.insert(f.name);
        skipSpace();
        return take(':') ? true : fail(kSyntax);
    }

    bool parse(QJsonValue& result) {
        std::vector<Frame> stack;
        while (true) {
            // --- one value starts here
            skipSpace();
            if (atEnd()) return fail(kSyntax);
            QJsonValue value;
            const bool openObject = peek() == '{';
            if (openObject || peek() == '[') {
                ++pos_;
                stack.emplace_back();
                stack.back().isObject = openObject;
                if (static_cast<int>(stack.size()) > maxDepth_) tooDeep_ = true;
                skipSpace();
                if (!take(openObject ? '}' : ']')) {
                    if (openObject && !memberName(stack.back())) return false;
                    continue;  // its first value
                }
                value = closeTop(stack);
            } else if (!scalar(value)) {
                return false;
            }
            // --- a value is complete: hand it to its container, closing every container that ends right after it
            while (true) {
                if (stack.empty()) {
                    skipSpace();
                    if (!atEnd()) return fail(kSyntax);
                    result = value;
                    return true;
                }
                Frame& top = stack.back();
                if (static_cast<int>(stack.size()) <= maxDepth_) {
                    if (top.isObject) top.object.insert(top.name, value);
                    else top.array.append(value);
                }
                skipSpace();
                if (take(',')) {
                    if (top.isObject && !memberName(top)) return false;
                    break;  // the next value of this container
                }
                if (!take(top.isObject ? '}' : ']')) return fail(kSyntax);
                value = closeTop(stack);
            }
        }
    }

    static QJsonValue closeTop(std::vector<Frame>& stack) {
        const QJsonValue v = stack.back().isObject ? QJsonValue(stack.back().object) : QJsonValue(stack.back().array);
        stack.pop_back();
        return v;
    }

    const QString& s_;
    int maxDepth_;
    int pos_ = 0;
    bool tooDeep_ = false;
    const char* error_ = "";
};

/// RFC 3629: no overlong form, no surrogate, nothing above U+10FFFF, no truncated sequence.
bool isWellFormedUtf8(const QByteArray& b) {
    const auto at = [&b](int i) { return static_cast<unsigned char>(b.at(i)); };
    const int n = b.size();
    for (int i = 0; i < n;) {
        const unsigned c = at(i);
        int extra = 0;
        unsigned lo = 0x80, hi = 0xBF;
        if (c < 0x80) extra = 0;
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) {
            extra = 2;
            if (c == 0xE0) lo = 0xA0;
            if (c == 0xED) hi = 0x9F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            extra = 3;
            if (c == 0xF0) lo = 0x90;
            if (c == 0xF4) hi = 0x8F;
        } else return false;
        if (i + extra >= n) return false;
        for (int k = 1; k <= extra; ++k) {
            const unsigned x = at(i + k);
            if (x < lo || x > hi) return false;
            lo = 0x80;
            hi = 0xBF;
        }
        i += extra + 1;
    }
    return true;
}

}  // namespace

StrictJson parseStrictJson(const QString& text, int maxDepth) { return Parser(text, maxDepth).run(); }

StrictJson parseStrictJsonUtf8(const QByteArray& utf8, int maxDepth) {
    if (!isWellFormedUtf8(utf8)) {
        StrictJson bad;
        bad.error = kUtf8;
        return bad;
    }
    // QTextCodec-free: QString::fromUtf8 drops a leading byte order mark, which RFC 8259 does not allow in a frame.
    if (utf8.startsWith("\xEF\xBB\xBF")) {
        StrictJson bad;
        bad.error = kSyntax;
        return bad;
    }
    return parseStrictJson(QString::fromUtf8(utf8), maxDepth);
}

}  // namespace mithnah::remote
