#include "update/path_rules.h"

#include <QStringList>

#include "update/update_errors.h"

namespace mithnah::update {
namespace {

common::Result<void> bad(const QString& path, const char* why) {
    return common::Error{errors::kBadPath, std::string(why) + ": " + path.toStdString()};
}

bool isDeviceName(const QString& segment) {
    QString base = segment.section(QLatin1Char('.'), 0, 0).toUpper();
    while (base.endsWith(QLatin1Char(' '))) base.chop(1);  // Windows ignores spaces before the extension: "CON .txt" is CON
    // P11, exactly the launcher's rule (launcher/core/formats.h isReservedDeviceName, ruling 447): a path the launcher refuses is never staged.
    static const char* const kFixed[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "CLOCK$"};
    for (const char* name : kFixed) {
        if (base == QLatin1String(name)) return true;
    }
    if (base.size() == 4 && (base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT")))) {
        const QChar d = base.at(3);
        // 0-9, and the Latin-1 superscripts 1, 2, 3 that Windows also reserves here.
        return (d >= QLatin1Char('0') && d <= QLatin1Char('9')) || d == QChar(0x00B9) || d == QChar(0x00B2) || d == QChar(0x00B3);
    }
    return false;
}

}  // namespace

common::Result<void> validatePackagePath(const QString& path) {
    if (path.isEmpty()) return bad(path, "empty path");
    if (path.toUtf8().size() > kMaxPathBytes) return bad(path, "path too long");
    if (path.compare(QLatin1String(".mithnah-tree"), Qt::CaseInsensitive) == 0) return bad(path, "reserved launcher file name");
    for (const QChar c : path) {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f) return bad(path, "control character");
        switch (u) {
            case '\\': return bad(path, "backslash");
            case ':': return bad(path, "colon (drive letter or alternate data stream)");
            case '<': case '>': case '"': case '|': case '?': case '*': return bad(path, "reserved character");
            default: break;
        }
    }
    if (path.startsWith(QLatin1Char('/'))) return bad(path, "absolute path");
    const QStringList segments = path.split(QLatin1Char('/'));
    if (segments.size() > kMaxPathDepth) return bad(path, "too deep");
    for (const QString& s : segments) {
        if (s.isEmpty()) return bad(path, "empty segment");
        if (s == QLatin1String(".") || s == QLatin1String("..")) return bad(path, "dot segment");
        if (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' '))) return bad(path, "segment ends in dot or space");
        for (int i = 0; i + 1 < s.size(); ++i) {
            if (s.at(i) == QLatin1Char('~') && s.at(i + 1).isDigit()) return bad(path, "8.3 short-name alias");
        }
        if (isDeviceName(s)) return bad(path, "DOS device name");
    }
    // Unpaired surrogates (not valid UTF-16, cannot round-trip through UTF-8 file names).
    for (int i = 0; i < path.size(); ++i) {
        const QChar c = path.at(i);
        if (c.isHighSurrogate()) {
            if (i + 1 >= path.size() || !path.at(i + 1).isLowSurrogate()) return bad(path, "unpaired surrogate");
            ++i;
        } else if (c.isLowSurrogate()) {
            return bad(path, "unpaired surrogate");
        }
    }
    return {};
}

common::Result<void> validatePackagePathUtf8(const QByteArray& utf8) {
    // Decoded behind one ASCII letter: fromUtf8() drops a byte order mark at the start of its input, and here U+FEFF is a character of the name.
    const QString path = QString::fromUtf8(QByteArray("x") + utf8).mid(1);
    if (path.toUtf8() != utf8) return bad(path, "not valid UTF-8");
    return validatePackagePath(path);
}

QString collisionKey(const QString& path) { return path.toCaseFolded(); }

}  // namespace mithnah::update
