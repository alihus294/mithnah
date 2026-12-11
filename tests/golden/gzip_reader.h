// Minimal gzip (RFC 1952) + DEFLATE (RFC 1951) reader for the committed golden fixtures (tests/golden/*.json.gz).
// Why our own: Qt 5's qUncompress reads only zlib streams with a Qt length prefix, the docker image has no zlib headers, and the Windows
// CI toolchain's zlib is not guaranteed. Test-only code, never shipped. Verifies the CRC-32 and ISIZE trailer of the (single) member.
#pragma once

#include <QByteArray>
#include <QString>

namespace mithnah::testing {

/// Decompresses a single-member gzip file. On any error returns false and sets `error`.
bool gunzip(const QByteArray& gz, QByteArray& out, QString& error);

/// Reads and decompresses a .gz file.
bool gunzipFile(const QString& path, QByteArray& out, QString& error);

}  // namespace mithnah::testing
