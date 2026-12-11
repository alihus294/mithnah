// The few JavaScript value rules the old config.js coerce() relies on, reproduced exactly so the importer sees a legacy file the way
// the old app saw it: Number(v) on a parsed JSON value, Math.round, String.prototype.trim and slice(0, n) (UTF-16 code units).
// Internal to core/legacy_import.
#pragma once

#include <QJsonValue>
#include <QString>

namespace mithnah::legacy_import::detail {

/// ECMAScript Number(v) for a value produced by JSON.parse: number -> itself, bool -> 0/1, null/undefined -> 0 / NaN,
/// string -> StringToNumber, array -> Number(String(array)), object -> NaN.
double jsNumber(const QJsonValue& v);
/// ECMAScript StringToNumber (whitespace-trimmed decimal, Infinity, 0x/0o/0b; empty -> 0; anything else NaN).
double jsStringToNumber(const QString& s);
/// Math.round: nearest integer, ties toward +infinity. NaN and infinities pass through.
double jsRound(double x);
/// String.prototype.trim (ECMAScript WhiteSpace + LineTerminator).
QString jsTrim(const QString& s);
/// True for an ECMAScript WhiteSpace or LineTerminator code unit.
bool isJsWhitespace(char16_t c);

}  // namespace mithnah::legacy_import::detail
