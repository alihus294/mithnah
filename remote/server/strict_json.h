// Strict JSON for one protocol frame (remote/protocol/README.md 2.1). QJsonDocument is not used on phone input: with a duplicate member
// name it silently keeps one value, so the server, the phone page and the tests could disagree about what was sent. This parser is
// total (any input gives a value or an error), does not recurse (a frame of 5,000 "[" costs heap, not stack) and rejects:
//   - anything RFC 8259 rejects (trailing commas, raw control characters, leading zeros, text after the value ...);
//   - two members of one object with the same name, compared after unescaping, at any depth;
//   - a lone surrogate in a string or a name, raw or escaped; input that is not well-formed UTF-8.
// Numbers become doubles, as in the browser (1.0 equals 1; 1e999 is infinite and then fails every schema bound).
#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QString>

namespace mithnah::remote {

struct StrictJson {
    bool ok = false;
    bool tooDeep = false;       ///< syntactically fine, but nested deeper than `maxDepth`: `value` is then incomplete
    QJsonValue value;
    const char* error = "";     ///< developer text when !ok ("duplicate name", "lone surrogate", "syntax")
};

/// `maxDepth`: containers nested deeper than this are checked but not built (a top-level object is depth 1).
StrictJson parseStrictJson(const QString& text, int maxDepth);
StrictJson parseStrictJsonUtf8(const QByteArray& utf8, int maxDepth);

}  // namespace mithnah::remote
