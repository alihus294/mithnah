// Which relative paths a package may name (manifest paths and zip entry names). Pure string rules, no OS path API, so the Linux tests
// prove the Windows cases. A path that passes can be appended to a directory with '/' and stays inside it on Windows and POSIX.
//
// A valid path:
//   - is 1..kMaxPathBytes bytes of UTF-8, at most kMaxPathDepth segments, separated by '/' only;
//   - contains no '\' (Windows separator), no ':' (drive letters "C:", alternate data streams "a:b"), no control characters, none of
//     < > " | ? *;
//   - does not start with '/' (absolute; "//server/share" UNC);
//   - has no empty segment ("a//b", trailing '/'), no "." or ".." segment;
//   - has no segment ending in '.' or ' ' (Windows drops them, so "a." would alias "a"), no "~<digit>" (8.3 short-name aliases such
//     as "MITHNA~1.EXE"), and no segment whose name before the first '.' is a DOS device (CON PRN AUX NUL CONIN$ CONOUT$ CLOCK$
//     COM0-9 LPT0-9 and COM/LPT with superscript 1-3, any case, spaces before the '.' ignored): the same device rule as the
//     launcher's isReservedDeviceName (launcher/core/formats.h), ruling 447;
//   - is not ".mithnah-tree" (any case): the launcher's own tree manifest in app\ (launcher/README.md section 2).
// These rules are a superset of the launcher's (launcher/core/formats.cpp isSafeRelativePath): every path accepted here is accepted
// there (tests/unit/update/test_update_roundtrip.cpp checks it).
// Two paths that differ only in case collide on Windows: collisionKey() is what a manifest must keep unique, and a directory must be
// spelled the same way in every path below it (manifest.cpp).
#pragma once

#include <QString>

#include "common/result.h"

namespace mithnah::update {

constexpr int kMaxPathBytes = 200;  // UTF-8 bytes, the launcher's limit
constexpr int kMaxPathDepth = 16;

/// Ok, or errors::kBadPath with the reason in the message.
common::Result<void> validatePackagePath(const QString& path);

/// Case-folded form used to detect two entries that are the same file on Windows.
QString collisionKey(const QString& path);

}  // namespace mithnah::update
