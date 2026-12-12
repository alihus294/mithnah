#include "update_test_support.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "miniz.h"
#include "monocypher-ed25519.h"
#include "update/manifest.h"
#include "update/package.h"

namespace mithnah::update::test {
namespace {

[[noreturn]] void die(const char* what) {
    qFatal("update test support: %s", what);
    std::abort();
}

QByteArray keyFile(const char* name, const char* ext) {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tools/update/test-keys/") + QLatin1String(name) + QLatin1String(ext));
    if (!f.open(QIODevice::ReadOnly)) die("cannot open test key");
    return f.readAll();
}

}  // namespace

QByteArray testSeed(const char* name) {
    for (const QByteArray& line : keyFile(name, ".key").split('\n')) {
        if (line.startsWith("seed ")) return QByteArray::fromHex(line.mid(5).trimmed());
    }
    die("no seed line");
}

PublicKey testPublicKey(const char* name) {
    auto k = publicKeyFromHex(keyFile(name, ".pub").trimmed());
    if (!k.ok()) die("bad test public key");
    return k.value();
}

TrustedKeys trustA() {
    TrustedKeys t;
    t.keys.push_back(testPublicKey("test-key-a"));
    return t;
}

QByteArray ed25519Sign(const QByteArray& seed, const QByteArray& message) {
    if (seed.size() != 32) die("seed size");
    std::uint8_t s[32];
    std::memcpy(s, seed.constData(), 32);
    std::uint8_t sk[64];
    std::uint8_t pk[32];
    crypto_ed25519_key_pair(sk, pk, s);  // wipes s
    std::uint8_t sig[64];
    crypto_ed25519_sign(sig, sk, reinterpret_cast<const std::uint8_t*>(message.constData()), static_cast<size_t>(message.size()));
    return QByteArray(reinterpret_cast<const char*>(sig), 64);
}

QByteArray sha512Hex(const QByteArray& data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex(); }

QJsonObject fileEntry(const QString& path, const QByteArray& data, const char* source) {
    QJsonObject o;
    o.insert(QStringLiteral("path"), path);
    o.insert(QStringLiteral("size"), static_cast<double>(data.size()));
    o.insert(QStringLiteral("sha512"), QString::fromLatin1(sha512Hex(data)));
    o.insert(QStringLiteral("source"), QString::fromLatin1(source));
    return o;
}

QJsonObject manifestObject(const QString& version, const QJsonArray& files, const QString& baseVersion) {
    QJsonObject o;
    o.insert(QStringLiteral("format"), 1);
    o.insert(QStringLiteral("product"), QStringLiteral("mithnah"));
    o.insert(QStringLiteral("version"), version);
    o.insert(QStringLiteral("kind"), baseVersion.isEmpty() ? QStringLiteral("full") : QStringLiteral("delta"));
    if (!baseVersion.isEmpty()) o.insert(QStringLiteral("baseVersion"), baseVersion);
    o.insert(QStringLiteral("files"), files);
    return o;
}

QByteArray toJson(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

void writeZip(const QString& path, const Entries& entries) {
    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) die("zip init");
    for (const auto& e : entries) {
        if (!mz_zip_writer_add_mem(&zip, e.first.constData(), e.second.constData(), static_cast<size_t>(e.second.size()),
                                   MZ_DEFAULT_COMPRESSION)) {
            die("zip add");
        }
    }
    void* buf = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &buf, &size)) die("zip finalize");
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) die("zip write");
    f.write(static_cast<const char*>(buf), static_cast<qint64>(size));
    f.close();
    mz_free(buf);  // finalize_heap_archive hands the buffer to the caller
    mz_zip_writer_end(&zip);
}

void replaceInFile(const QString& path, const QByteArray& from, const QByteArray& to) {
    if (from.size() != to.size()) die("replace sizes differ");
    QByteArray bytes = readAll(path);
    if (!bytes.contains(from)) die("replace: pattern not found");
    bytes.replace(from, to);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) die("replace write");
    f.write(bytes);
}

void writePackage(const QString& path, const QJsonObject& m, const std::vector<std::pair<QString, QByteArray>>& payload,
                  const QByteArray& seed) {
    const QByteArray manifest = toJson(m);
    Entries e;
    e.emplace_back(kManifestEntry, manifest);
    e.emplace_back(kSignatureEntry, ed25519Sign(seed.isEmpty() ? testSeed("test-key-a") : seed, manifest));
    for (const auto& p : payload) e.emplace_back(QByteArray(kPayloadPrefix) + p.first.toUtf8(), p.second);
    writeZip(path, e);
}

void writeTreeFile(const QString& dir, const QString& rel, const QByteArray& data) {
    const QString full = dir + QLatin1Char('/') + rel;
    QDir().mkpath(QFileInfo(full).absolutePath());
    QFile f(full);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) die("tree write");
    f.write(data);
}

QByteArray readAll(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray();
    return f.readAll();
}

}  // namespace mithnah::update::test
