// Which relative paths a package may name (manifest paths and zip entry names). Pure string rules, no OS path API, so the Linux tests
// prove the Windows cases. A path that passes can be appended to a directory with '/' and stays inside it on Windows and POSIX.
//
// The rules are P1-P11 of docs/rebuild/UPDATE-PACKAGE-RULES.md: one written set for the app, the launcher (launcher/core/formats.cpp) and the builder
// (tools/update/mup.py), held together by the shared vectors tests/data/update_package_rules.json (test_update_rules, test_launcher_rules,
// test_update_tools). The launcher's verdict on a path equals this one in both directions (ruling 447): a path it refused alone would be staged here
// and thrown away there, again and again. Walls in the field run the rules of their release, so nothing here may become looser or stricter alone.
// Two paths that differ only in case collide on Windows: collisionKey() is what a manifest must keep unique, and a directory must be
// spelled the same way in every path below it (manifest.cpp).
#pragma once

#include <QByteArray>
#include <QString>

#include "common/result.h"

namespace mithnah::update {

constexpr int kMaxPathBytes = 200;  // P1: UTF-8 bytes
constexpr int kMaxPathDepth = 16;   // P7

/// Ok, or errors::kBadPath with the reason in the message.
common::Result<void> validatePackagePath(const QString& path);

/// The same for the raw bytes of a zip entry name; bytes that are not valid UTF-8 (P2) are errors::kBadPath too.
common::Result<void> validatePackagePathUtf8(const QByteArray& utf8);

/// Case-folded form used to detect two entries that are the same file on Windows.
QString collisionKey(const QString& path);

}  // namespace mithnah::update
