// Test helpers for core/update: the committed TEST keys (tools/update/test-keys, never trusted by a shipped build), Ed25519 signing
// with Monocypher, manifest JSON and hostile zip packages written with miniz's heap writer.
#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <utility>
#include <vector>

#include "update/crypto.h"

namespace mithnah::update::test {

/// 32-byte seed of tools/update/test-keys/<name>.key ("test-key-a" or "test-key-b").
QByteArray testSeed(const char* name);
/// Public key of tools/update/test-keys/<name>.pub.
PublicKey testPublicKey(const char* name);
/// TrustedKeys holding only test-key-a.
TrustedKeys trustA();

QByteArray ed25519Sign(const QByteArray& seed, const QByteArray& message);
QByteArray sha512Hex(const QByteArray& data);

/// One manifest file entry {"path","size","sha512","source"} for `data`.
QJsonObject fileEntry(const QString& path, const QByteArray& data, const char* source = "package");
/// Manifest object; kind "full" unless base is given.
QJsonObject manifestObject(const QString& version, const QJsonArray& files, const QString& baseVersion = QString());
QByteArray toJson(const QJsonObject& o);

using Entries = std::vector<std::pair<QByteArray, QByteArray>>;
/// Writes a zip with the entries in order (deflate). Names may be anything except a leading '/' (miniz refuses those): use
/// replaceInFile afterwards to plant such a name.
void writeZip(const QString& path, const Entries& entries);
/// Byte-replaces every occurrence of `from` with `to` (same length) in a file: plants names miniz's writer would refuse.
void replaceInFile(const QString& path, const QByteArray& from, const QByteArray& to);

/// Signed package (key A unless seed given) with manifest `m` and payload `payload` (path -> bytes).
void writePackage(const QString& path, const QJsonObject& m, const std::vector<std::pair<QString, QByteArray>>& payload,
                  const QByteArray& seed = QByteArray());

/// Writes `data` to dir/rel, creating directories.
void writeTreeFile(const QString& dir, const QString& rel, const QByteArray& data);
QByteArray readAll(const QString& path);

}  // namespace mithnah::update::test
