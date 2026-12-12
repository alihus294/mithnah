#include "log/redact.h"

#include <QRegularExpression>

namespace mithnah::log {

namespace {

const QString kMarker = QStringLiteral("[redacted]");

// Digits of any script (Latin, Arabic-Indic U+0660.., Persian U+06F0..): an operator may type the PIN in any of them.
const QString kDigit = QStringLiteral("\\p{Nd}");

QString normalisedKey(const QString& key) {
    QString k;
    k.reserve(key.size());
    for (const QChar c : key) {
        if (c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char(' ')) continue;
        k.append(c.toLower());
    }
    return k;
}

// The keys' word list (see redact.h). Matching is "ends with" on the normalised name, so settingsPinHash, newPin, deviceToken
// and pair_code all match while mapping, portNumber and bytes do not.
bool endsWithAny(const QString& k, std::initializer_list<const char*> suffixes) {
    for (const char* s : suffixes)
        if (k.endsWith(QLatin1String(s))) return true;
    return false;
}

// key=value, key: value, "key":"value", "key": 1234, key="value", and the same with escaped quotes (\"key\":\"value\": JSON printed by
// QDebug without noquote(), or JSON inside a JSON string). Also a quoted value inside one wrapper: key=QByteArray("value") and
// "key":["value"]. Group 1 = key, 2 = separator part (incl. closing quote), 3 = value.
const QRegularExpression& keyValueRe() {
    static const QRegularExpression re(
        QStringLiteral("(?<![A-Za-z0-9_])([A-Za-z][A-Za-z0-9_-]{0,40})(\\\\*[\"']?\\s*[:=]\\s*)((?:(?:[A-Za-z_][A-Za-z0-9_:]{0,40})?\\(|\\[)\\s*\\\\*\"[^\"]*\"?|\\\\*\"[^\"]*\"?|'[^']*'?|[^\\s,;&\"'}\\]]+)"));
    return re;
}

// "pin 1234", "PIN: 1234", "pair code 123456", "رمز 1234": a word that names a secret, then 4-8 digits.
const QRegularExpression& wordDigitsRe() {
    static const QRegularExpression re(
        QStringLiteral("((?:\\bpin(?:\\s*code)?|\\bpair(?:ing)?[ _-]?code|\\bpasscode|\\bpassword|\\bcode|(?:رمز|الرمز|كود|الكود)(?:\\s+(?:السري|سري))?|(?:الرقم|رقم)\\s+(?:السري|سري))\\W{0,3}\\s*)(")
            + kDigit + QStringLiteral("{4,8})(?!") + kDigit + QStringLiteral(")"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return re;
}

const QRegularExpression& fragmentRe() {
    static const QRegularExpression re(QStringLiteral("(#p=)([^\\s\"'<>&,;)]*)"));
    return re;
}

const QRegularExpression& hexRe() {
    static const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9])[0-9A-Fa-f]{32,}(?![A-Za-z0-9])"));
    return re;
}

// The three secrets of secrets.json as STANDARD base64 have exactly two shapes, whatever stands next to them: 16 bytes (salt) = 22
// characters and "==", 32 bytes (PIN hash, token hash) = 43 characters and "=".
const QRegularExpression& paddedBase64Re() {
    static const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9+/])(?:[A-Za-z0-9+/]{43}=|[A-Za-z0-9+/]{22}==)(?![A-Za-z0-9+/=])"));
    return re;
}

// A word that names a salt, hash or token, then (after blanks, quotes, brackets, an arrow or a wrapper like `QByteArray(`) a run of 16
// or more base64 characters: `salt "x"` is what qDebug() << "salt" << x prints; also `token hash x`, `hash -> x`.
const QRegularExpression& wordBase64Re() {
    static const QRegularExpression re(
        QStringLiteral("((?<![A-Za-z0-9])[A-Za-z0-9_-]{0,40}(?:salt|hash|sha-?256|digest|token|secret)"
                       "[\\s\\\\\"'\\[\\](){}<>:=,;|~-]{1,12}(?:[A-Za-z_][A-Za-z0-9_:]{0,40}\\([\\s\\\\\"']{0,4})?)"
                       "([A-Za-z0-9+/_-]{16,}={0,2})"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

const QRegularExpression& base64urlRe() {
    static const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9_-])[A-Za-z0-9_-]{40,}(?![A-Za-z0-9_-])"));
    return re;
}

int classCount(const QString& s) {
    bool up = false, low = false, dig = false;
    for (const QChar c : s) {
        if (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) up = true;
        else if (c >= QLatin1Char('a') && c <= QLatin1Char('z')) low = true;
        else if (c >= QLatin1Char('0') && c <= QLatin1Char('9')) dig = true;
    }
    return int(up) + int(low) + int(dig);
}

// Random bytes in base64 mix the character classes; a long word, a snake_case name or a lower-case path does not.
bool looksRandom(const QString& run) { return run.endsWith(QLatin1Char('=')) || classCount(run) == 3; }

// Drops one wrapper around a quoted value: `QByteArray("x"` and `["x"` -> `"x"`.
QString unwrapped(const QString& value) {
    static const QRegularExpression wrapper(QStringLiteral("^(?:(?:[A-Za-z_][A-Za-z0-9_:]{0,40})?\\(|\\[)\\s*(?=\\\\*\")"));
    const auto m = wrapper.match(value);
    return m.hasMatch() ? value.mid(m.capturedLength()) : value;
}

// Index of the value's opening quote, plain or escaped (backslashes before it); -1 when it is not quoted.
int openingQuoteAt(const QString& value) {
    int i = 0;
    while (i < value.size() && value.at(i) == QLatin1Char('\\')) ++i;
    return i < value.size() && (value.at(i) == QLatin1Char('"') || value.at(i) == QLatin1Char('\'')) ? i : -1;
}
// The value without its quotes.
QString unquoted(const QString& value) {
    const int q = openingQuoteAt(value);
    if (q < 0) return value;
    QString v = value.mid(q + 1);
    if (v.endsWith(value.at(q))) v.chop(1);
    for (int i = 0; i < q && v.endsWith(QLatin1Char('\\')); ++i) v.chop(1);
    return v;
}

// The pairing frame is {"type":"auth.pair","payload":{"method":"code","code":"482913",...}} (remote/protocol): a bare key "code" is not
// secret in general (error codes, "code=storage.io"), but with 4-8 digits as its value it is the pairing code or a PIN.
bool isPairCodeField(const QString& key, QString value) {
    if (normalisedKey(key) != QLatin1String("code")) return false;
    value = unquoted(value);
    if (value.size() < 4 || value.size() > 8) return false;
    for (const QChar c : value)
        if (!c.isDigit()) return false;
    return true;
}

// Phase 4-6 ruling 8: secrets.json stores the PBKDF2 salt, the PIN hash and the device token hashes as STANDARD base64 ('+', '/',
// '='), which the base64url shape rule below never matches whole. A key ending in hash / sha256 / digest (pin "hash",
// "tokenSha256", ...) with a base64-looking value of 16 or more characters is therefore redacted too. Other values of such keys
// ("hash":"none", "hash=on") are kept; 32+ hex digits are caught by the hex rule anyway.
bool isHashLikeField(const QString& key, QString value) {
    const QString k = normalisedKey(key);
    if (!endsWithAny(k, {"hash", "sha256", "digest"})) return false;
    value = unquoted(value);
    static const QRegularExpression b64(QStringLiteral("^[A-Za-z0-9+/_-]{16,}={0,2}$"));
    return b64.match(value).hasMatch();
}

bool isMarker(QString value) {
    value = unquoted(value);
    return value.startsWith(QLatin1String("[redacted"));
}

const QRegularExpression& bearerRe() {
    static const QRegularExpression re(QStringLiteral("(\\bbearer\\s+)(?!\\[redacted)([A-Za-z0-9._~+/=-]+)"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re;
}

QString redactBearer(const QString& text) {
    QString out;
    int last = 0;
    auto it = bearerRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += text.mid(last, m.capturedStart(2) - last) + kMarker;
        last = m.capturedEnd(2);
    }
    return out + text.mid(last);
}

QString redactFragments(const QString& text) {
    if (!text.contains(QLatin1String("#p="))) return text;
    QString out;
    int last = 0;
    auto it = fragmentRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += text.mid(last, m.capturedStart() - last);
        out += m.captured(1) + kMarker;
        last = m.capturedEnd();
    }
    return out + text.mid(last);
}

QString redactKeyValues(const QString& text) {
    QString out;
    int last = 0;
    int from = 0;
    for (auto m = keyValueRe().match(text, from); m.hasMatch(); m = keyValueRe().match(text, from)) {
        const QString whole = m.captured(3);
        const QString value = unwrapped(whole);
        from = m.capturedEnd(3);
        if (isMarker(value)) continue;  // already redacted: keeps redact() idempotent
        if (!isSensitiveKey(m.captured(1)) && !isPairCodeField(m.captured(1), value) && !isHashLikeField(m.captured(1), value)) {
            from = m.capturedStart(3);  // the value of a harmless key can itself hold key=value: args=["token=..."], msg="pin: 1"
            continue;
        }
        out += text.mid(last, m.capturedStart(3) - last) + whole.left(whole.size() - value.size());
        const QString quote = value.left(openingQuoteAt(value) + 1);  // empty, " or ', or the escaped form
        out += quote + kMarker + quote;
        last = m.capturedEnd(3);
    }
    return out + text.mid(last);
}

QString redactWordDigits(const QString& text) {
    QString out;
    int last = 0;
    auto it = wordDigitsRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += text.mid(last, m.capturedStart(2) - last) + kMarker;
        last = m.capturedEnd(2);
    }
    return out + text.mid(last);
}

QString redactHex(const QString& text) {
    QString out;
    int last = 0;
    auto it = hexRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += text.mid(last, m.capturedStart() - last) + QStringLiteral("[redacted-hex]");
        last = m.capturedEnd();
    }
    return out + text.mid(last);
}

QString redactPaddedBase64(const QString& text) {
    QString out;
    int last = 0;
    auto it = paddedBase64Re().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += text.mid(last, m.capturedStart() - last) + QStringLiteral("[redacted-base64]");
        last = m.capturedEnd();
    }
    return out + text.mid(last);
}

QString redactWordBase64(const QString& text) {
    QString out;
    int last = 0;
    int from = 0;
    for (auto m = wordBase64Re().match(text, from); m.hasMatch(); m = wordBase64Re().match(text, from)) {
        from = m.capturedEnd(2);
        if (!looksRandom(m.captured(2))) {
            from = m.capturedStart(2);  // the run may itself start with such a word
            continue;
        }
        out += text.mid(last, m.capturedStart(2) - last) + kMarker;
        last = m.capturedEnd(2);
    }
    return out + text.mid(last);
}

QString redactBase64url(const QString& text) {
    QString out;
    int last = 0;
    auto it = base64urlRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        if (classCount(m.captured()) < 2) continue;
        out += text.mid(last, m.capturedStart() - last) + QStringLiteral("[redacted-token]");
        last = m.capturedEnd();
    }
    return out + text.mid(last);
}

}  // namespace

bool isSensitiveKey(const QString& key) {
    const QString k = normalisedKey(key);
    if (k.isEmpty()) return false;
    return endsWithAny(k, {"pin", "pincode", "passcode", "password", "passwd", "secret", "token", "salt", "paircode", "pairingcode",
                           "apikey", "authorization", "bearer", "pinhash", "tokenhash", "passwordhash", "secrethash"});
}

QString redact(const QString& text) {
    if (text.isEmpty()) return text;
    // Order matters: explicit forms first (they keep the key visible), shapes last (they catch what has no key).
    QString s = redactFragments(text);
    s = redactBearer(s);
    s = redactKeyValues(s);
    s = redactWordDigits(s);
    s = redactWordBase64(s);
    s = redactPaddedBase64(s);
    s = redactHex(s);
    s = redactBase64url(s);
    return s;
}

QByteArray redactUtf8(const QByteArray& text) { return redact(QString::fromUtf8(text)).toUtf8(); }

}  // namespace mithnah::log
