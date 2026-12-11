#include "legacy_import/detail/js_value.h"

#include <QByteArray>
#include <QJsonArray>

#include <cmath>
#include <limits>

namespace mithnah::legacy_import::detail {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

bool isDigit(QChar c, int base) {
    const char16_t u = c.unicode();
    if (base == 2) return u == '0' || u == '1';
    if (base == 8) return u >= '0' && u <= '7';
    if (base == 10) return u >= '0' && u <= '9';
    return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F');
}

int digitValue(QChar c) {
    const char16_t u = c.unicode();
    if (u >= '0' && u <= '9') return u - '0';
    if (u >= 'a' && u <= 'f') return u - 'a' + 10;
    return u - 'A' + 10;
}

// StrDecimalLiteral without the sign: digits [. digits?] | . digits, then an optional exponent. Returns false on anything else.
bool isDecimalLiteral(const QString& s) {
    int i = 0;
    const int n = s.size();
    int intDigits = 0;
    while (i < n && isDigit(s[i], 10)) {
        ++i;
        ++intDigits;
    }
    int fracDigits = 0;
    if (i < n && s[i] == QLatin1Char('.')) {
        ++i;
        while (i < n && isDigit(s[i], 10)) {
            ++i;
            ++fracDigits;
        }
    }
    if (intDigits == 0 && fracDigits == 0) return false;
    if (i < n && (s[i] == QLatin1Char('e') || s[i] == QLatin1Char('E'))) {
        ++i;
        if (i < n && (s[i] == QLatin1Char('+') || s[i] == QLatin1Char('-'))) ++i;
        int expDigits = 0;
        while (i < n && isDigit(s[i], 10)) {
            ++i;
            ++expDigits;
        }
        if (expDigits == 0) return false;
    }
    return i == n;
}

}  // namespace

bool isJsWhitespace(char16_t c) {
    switch (c) {
    case 0x0009: case 0x000A: case 0x000B: case 0x000C: case 0x000D: case 0x0020: case 0x00A0: case 0x1680:
    case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
        return true;
    default:
        return c >= 0x2000 && c <= 0x200A;
    }
}

QString jsTrim(const QString& s) {
    int begin = 0;
    int end = s.size();
    while (begin < end && isJsWhitespace(s[begin].unicode())) ++begin;
    while (end > begin && isJsWhitespace(s[end - 1].unicode())) --end;
    return s.mid(begin, end - begin);
}

double jsStringToNumber(const QString& raw) {
    const QString s = jsTrim(raw);
    if (s.isEmpty()) return 0.0;
    // 0x / 0o / 0b: no sign allowed, at least one digit, value may exceed 2^53 (rounded like JS: accumulate in double).
    if (s.size() >= 2 && s[0] == QLatin1Char('0')) {
        const QChar p = s[1].toLower();
        const int base = p == QLatin1Char('x') ? 16 : p == QLatin1Char('o') ? 8 : p == QLatin1Char('b') ? 2 : 0;
        if (base != 0) {
            if (s.size() == 2) return kNaN;
            double value = 0;
            for (int i = 2; i < s.size(); ++i) {
                if (!isDigit(s[i], base)) return kNaN;
                value = value * base + digitValue(s[i]);
            }
            return value;
        }
    }
    QString body = s;
    double sign = 1.0;
    if (body[0] == QLatin1Char('+') || body[0] == QLatin1Char('-')) {
        if (body[0] == QLatin1Char('-')) sign = -1.0;
        body = body.mid(1);
    }
    if (body == QLatin1String("Infinity")) return sign * kInf;
    if (!isDecimalLiteral(body)) return kNaN;
    bool ok = false;
    // QByteArray::toDouble is locale-independent ("C"). On overflow it reports !ok with an infinite value; underflow gives 0.
    const double v = body.toLatin1().toDouble(&ok);
    if (!ok) {
        if (std::isinf(v)) return sign * kInf;
        // Underflow (e.g. "1e-400"): JavaScript gives 0.
        return sign * 0.0;
    }
    return sign * v;
}

double jsNumber(const QJsonValue& v) {
    switch (v.type()) {
    case QJsonValue::Double:
        return v.toDouble();
    case QJsonValue::Bool:
        return v.toBool() ? 1.0 : 0.0;
    case QJsonValue::Null:
        return 0.0;
    case QJsonValue::String:
        return jsStringToNumber(v.toString());
    case QJsonValue::Array: {
        // Number(array) = Number(array.join(",")): two or more elements always contain a comma, which no number literal has.
        const QJsonArray a = v.toArray();
        if (a.isEmpty()) return 0.0;
        if (a.size() > 1) return kNaN;
        const QJsonValue e = a.at(0);
        if (e.isBool() || e.isObject()) return kNaN;  // "true"/"false"/"[object Object]"
        return jsNumber(e);  // null -> "" -> 0, number -> itself, string -> parsed, array -> recursive
    }
    case QJsonValue::Object:
    case QJsonValue::Undefined:
        return kNaN;
    }
    return kNaN;
}

double jsRound(double x) {
    if (!std::isfinite(x)) return x;
    double r = std::floor(x);
    if (x - r >= 0.5) r += 1.0;
    return r;
}

}  // namespace mithnah::legacy_import::detail
