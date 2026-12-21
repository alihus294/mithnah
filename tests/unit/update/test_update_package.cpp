// core/update package verification, staging and USB scan (work order 6B checks: tampered file, tampered manifest, bad signature,
// downgrade, wrong-base delta, manifest path traversal incl. ../, absolute, drive letters, UNC, ADS ':').
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QMap>
#include <QTemporaryDir>
#include <QtTest>

#include "update/crypto.h"
#include "update/package.h"
#include "update/path_rules.h"
#include "update/staging.h"
#include "update/update_errors.h"
#include "update/usb_scan.h"
#include "update_test_support.h"
#include "update_trusted_keys_config.h"  // the same generated macros core/update/crypto.cpp reads (core/update/CMakeLists.txt)

using namespace mithnah;
using namespace mithnah::update;
using namespace mithnah::update::test;

namespace {

const QByteArray kExe = "exe version 1.1.0 ................................................";
const QByteArray kDll = QByteArray(5000, 'd');

VerifyContext ctxFor(const QString& installed, const QString& appDir = QString()) {
    VerifyContext c;
    c.trusted = trustA();
    parseVersion(installed.toStdString(), &c.installed);
    c.installedAppDir = appDir;
    return c;
}

std::string codeOf(const common::Result<VerifiedPackage>& r) { return r.ok() ? std::string("ok") : r.error().code; }

// Ruling 317: a build with a production key compiled in (release.yml, ci.yml keyed-release-config) is tested against exactly that key.
// The macros are always string literals ("" = slot unused), so the branch is chosen by their length at compile time; both branches compile.
constexpr bool kKeyedBuild = sizeof(MITHNAH_UPDATE_PUBKEY_A_HEX) > 1 || sizeof(MITHNAH_UPDATE_PUBKEY_B_HEX) > 1;

[[maybe_unused]] QByteArray keyHex(const PublicKey& k) { return QByteArray(reinterpret_cast<const char*>(k.data()), int(k.size())).toHex(); }

}  // namespace

namespace {
/// The real file system; writes down what was flushed, and what staging\ looked like at that moment. One step may fail.
class RecordingOps final : public storage::FileOps {
public:
    explicit RecordingOps(const QString& updateDir) : update_(updateDir) {}
    QStringList log;       // "flush <path>", "sync <dir>", relative to the update folder
    QString failAt;        // this entry fails
    bool afterPublishing = false;  // something other than the update folder itself was flushed when staging\ was already there

    common::Status step(const QString& what, const QString& path) {
        const QString rel = QDir(update_).relativeFilePath(path);
        log << what + QLatin1Char(' ') + rel;
        if (rel != QLatin1String(".") && QFile::exists(update_ + QStringLiteral("/staging"))) afterPublishing = true;
        return log.last() == failAt ? common::Status::failure(storage::kErrIo, "test") : common::Status::success();
    }
    common::Result<QByteArray> readAll(const QString& p) override { return real_.readAll(p); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override {
        auto f = real_.createTruncate(p);
        if (!f) return f.error();
        return std::unique_ptr<storage::WritableFile>(new File(this, p, std::move(f.value())));
    }
    common::Status replace(const QString& a, const QString& b) override { return real_.replace(a, b); }
    common::Status syncDir(const QString& d) override {
        if (common::Status s = step(QStringLiteral("sync"), d); !s) return s;
        return real_.syncDir(d);
    }
    common::Status remove(const QString& p) override { return real_.remove(p); }
    bool exists(const QString& p) override { return real_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return real_.listFiles(d); }
    void pause(int) override {}

private:
    class File final : public storage::WritableFile {
    public:
        File(RecordingOps* ops, const QString& path, std::unique_ptr<storage::WritableFile> real) : ops_(ops), path_(path), real_(std::move(real)) {}
        common::Status write(const QByteArray& b) override { return real_->write(b); }
        common::Status flush() override {
            if (common::Status s = ops_->step(QStringLiteral("flush"), path_); !s) return s;
            return real_->flush();
        }
        common::Status close() override { return real_->close(); }

    private:
        RecordingOps* ops_;
        QString path_;
        std::unique_ptr<storage::WritableFile> real_;
    };
    storage::FileOps& real_ = storage::platformFileOps();
    QString update_;
};
}  // namespace

class TestUpdatePackage : public QObject {
    Q_OBJECT

private:
    QTemporaryDir tmp_;
    QString path(const QString& name) const { return tmp_.filePath(name); }

    QString goodFull(const QString& name = QStringLiteral("good.mup")) {
        const QString p = path(name);
        writePackage(p, manifestObject(QStringLiteral("1.1.0"), QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry("lib/qt.dll", kDll)}),
                     {{"mithnah.exe", kExe}, {"lib/qt.dll", kDll}});
        return p;
    }

private slots:
    void rfc8032VectorsWithMonocypher() {
        // RFC 8032 section 7.1 TEST 2: Monocypher's optional Ed25519 is the standard one (not its BLAKE2b EdDSA).
        TrustedKeys t;
        t.keys.push_back(publicKeyFromHex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c").value());
        const QByteArray sig = QByteArray::fromHex(
            "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");
        QVERIFY(verifySignature(QByteArray::fromHex("72"), sig, t).ok());
        QCOMPARE(verifySignature(QByteArray::fromHex("73"), sig, t).error().code, std::string(errors::kBadSignature));
        QCOMPARE(ed25519Sign(QByteArray::fromHex("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb"), QByteArray::fromHex("72")).toHex(),
                 sig.toHex());
        // Second slot (rotation key) also verifies.
        TrustedKeys two = trustA();
        two.keys.push_back(t.keys[0]);
        QCOMPARE(verifySignature(QByteArray::fromHex("72"), sig, two).value(), 1);
        QVERIFY(!publicKeyFromHex(QByteArray(64, '0')).ok());
        QVERIFY(!publicKeyFromHex("zz").ok());
    }

    void productionKeysEmptyByDefault() {  // name kept (docs/rebuild/phase4-6/Step1-6B.md); keyed builds take the second branch
        // Ruling 14: the default build trusts nothing; a keyed build trusts exactly its keys (ruling 317). The marker line says which
        // branch ran (ci.yml keyed-release-config and release.yml fail unless the keyed branch ran in a keyed build).
        if constexpr (!kKeyedBuild) {
            qInfo("MITHNAH-KEYED-BRANCH: default");
            // No key configured in the repo build -> nothing is trusted -> every package is refused.
            QVERIFY(productionTrustedKeys().empty());
            VerifyContext c = ctxFor("1.0.0");
            c.trusted = productionTrustedKeys();
            QCOMPARE(codeOf(verifyPackage(goodFull(), c)), std::string(errors::kNoTrustedKey));
        } else {
            qInfo("MITHNAH-KEYED-BRANCH: keyed");
            // Exactly the configured slots, A then B, nothing else; B only when configured.
            std::vector<PublicKey> expected;
            for (const char* hex : {MITHNAH_UPDATE_PUBKEY_A_HEX, MITHNAH_UPDATE_PUBKEY_B_HEX}) {
                const QByteArray h(hex);
                if (h.isEmpty()) continue;
                const auto key = publicKeyFromHex(h);
                QVERIFY2(key.ok(), h.constData());
                expected.push_back(key.value());
            }
            const TrustedKeys production = productionTrustedKeys();
            QCOMPARE(production.keys.size(), expected.size());
            for (size_t i = 0; i < expected.size(); ++i) QCOMPARE(keyHex(production.keys[i]), keyHex(expected[i]));
            // The committed test key must not be one of them (tools/ci/check_release_keys.py refuses that for a release).
            const PublicKey testKeyA = testPublicKey("test-key-a");
            for (const PublicKey& k : production.keys) QVERIFY2(keyHex(k) != keyHex(testKeyA), "a production slot holds test-key-a");
            // A good package signed by test-key-a (goodFull) is refused under the production keys: the key does not match.
            VerifyContext c = ctxFor("1.0.0");
            c.trusted = production;
            const std::string code = codeOf(verifyPackage(goodFull(), c));
            QVERIFY(code != std::string(errors::kNoTrustedKey));
            QCOMPARE(code, std::string(errors::kBadSignature));
        }
    }

    void keyedBuildAcceptsAPackageSignedWithItsKey() {
        // Ruling 366: ci.yml keyed-release-config signs one small package (tools/update/mkupdate.py) with the fresh slot-A key it compiled in, and
        // the same package with the committed test key; their paths come in MITHNAH_KEYED_MUP and MITHNAH_KEYED_MUP_TESTKEY. The product's
        // verifier with the compiled-in keys (productionTrustedKeys) must accept the first, from slot A, and refuse the second.
        const QString good = qEnvironmentVariable("MITHNAH_KEYED_MUP");
        const QString testSigned = qEnvironmentVariable("MITHNAH_KEYED_MUP_TESTKEY");
        if (good.isEmpty() && testSigned.isEmpty()) QSKIP("MITHNAH_KEYED_MUP is not set (only ci.yml keyed-release-config gives the packages)");
        QVERIFY2(kKeyedBuild, "MITHNAH_KEYED_MUP is set, but this build has no update key compiled in");
        QVERIFY2(QFile::exists(good), qPrintable(QStringLiteral("MITHNAH_KEYED_MUP: no file ") + good));
        QVERIFY2(QFile::exists(testSigned), qPrintable(QStringLiteral("MITHNAH_KEYED_MUP_TESTKEY: no file ") + testSigned));
        VerifyContext c = ctxFor("1.0.0");
        c.trusted = productionTrustedKeys();
        const auto accepted = verifyPackage(good, c);
        QVERIFY2(accepted.ok(), accepted.ok() ? "" : (accepted.error().code + ": " + accepted.error().message).c_str());
        QCOMPARE(accepted.value().keySlot, 0);
        qInfo("MITHNAH-KEYED-PACKAGE: accepted");
        QCOMPARE(codeOf(verifyPackage(testSigned, c)), std::string(errors::kBadSignature));
        qInfo("MITHNAH-KEYED-PACKAGE: test key refused");
    }

    void acceptsGoodFullPackage() {
        auto r = verifyPackage(goodFull(), ctxFor("1.0.0"));
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().manifest.files.size(), size_t(2));
        QCOMPARE(r.value().keySlot, 0);
    }

    void rejectsTamperedFile() {
        const QString p = path("tampered-file.mup");
        // Manifest + signature are for kExe; the payload bytes differ (same length, so only the hash can catch it).
        QByteArray evil = kExe;
        evil[0] = 'E';
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", evil}});
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.0.0"))), std::string(errors::kHashMismatch));
        // Different length: refused before inflating.
        const QString p2 = path("tampered-size.mup");
        writePackage(p2, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe + "x"}});
        QCOMPARE(codeOf(verifyPackage(p2, ctxFor("1.0.0"))), std::string(errors::kHashMismatch));
    }

    // Ruling 855 Q10: verifyManifestOnly runs checks 1 to 6, the same code as the full verification, and does not inflate the payload. So a refusal of
    // checks 1 to 6 is the same code from both, and a payload whose bytes differ (check 7) passes it alone.
    void verifyManifestOnlyIsChecksOneToSix() {
        auto good = verifyManifestOnly(goodFull(), ctxFor("1.0.0"));
        QVERIFY2(good.ok(), good.ok() ? "" : good.error().message.c_str());
        QCOMPARE(good.value().manifest.files.size(), size_t(2));
        QCOMPARE(good.value().manifestBytes, verifyPackage(goodFull(), ctxFor("1.0.0")).value().manifestBytes);
        const QString evil = path("only-six-tampered.mup");
        QByteArray bytes = kExe;
        bytes[0] = 'E';
        writePackage(evil, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", bytes}});
        QVERIFY(verifyManifestOnly(evil, ctxFor("1.0.0")).ok());
        QCOMPARE(codeOf(verifyPackage(evil, ctxFor("1.0.0"))), std::string(errors::kHashMismatch));
        for (const char* installed : {"1.1.0", "1.2.0"}) {   // check 4
            QCOMPARE(codeOf(verifyManifestOnly(goodFull(), ctxFor(installed))), std::string(errors::kNotNewer));
            QCOMPARE(codeOf(verifyPackage(goodFull(), ctxFor(installed))), std::string(errors::kNotNewer));
        }
        const QString unsignedPkg = path("only-six-unsigned.mup");   // check 1
        writeZip(unsignedPkg, {{kManifestEntry, toJson(manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}))}, {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyManifestOnly(unsignedPkg, ctxFor("1.0.0"))), std::string(errors::kUnsigned));
        QCOMPARE(codeOf(verifyPackage(unsignedPkg, ctxFor("1.0.0"))), std::string(errors::kUnsigned));
        const QString extra = path("only-six-extra.mup");   // check 6
        writePackage(extra, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}, {"more.dll", kDll}});
        QCOMPARE(codeOf(verifyManifestOnly(extra, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
        QCOMPARE(codeOf(verifyPackage(extra, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
    }

    // Rulings 668, 659, 855 Q10: checkStaged says "intact" only for a staging\ that is exactly the package's signed manifest, and names what is wrong
    // otherwise. It writes nothing.
    void checkStagedComparesWithTheSignedManifest() {
        QTemporaryDir root;
        const QString update = root.filePath("update");
        QVERIFY(stagePackage(goodFull(), ctxFor("1.0.0"), update).ok());
        const auto snapshot = [&] {
            QMap<QString, QByteArray> m;
            QDirIterator it(update + "/staging", QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) { const QString f = it.next(); m.insert(f, readAll(f)); }
            return m;
        };
        const auto before = snapshot();
        StagedCheck c = checkStaged(goodFull(), ctxFor("1.0.0"), update);
        QVERIFY2(c.intact, c.why.c_str());
        QVERIFY(snapshot() == before);   // reads only
        const QString exe = update + "/staging/files/mithnah.exe";
        QByteArray b = kExe;
        b[0] = static_cast<char>(b[0] ^ 1);
        writeTreeFile(update, "staging/files/mithnah.exe", b);
        c = checkStaged(goodFull(), ctxFor("1.0.0"), update);
        QVERIFY(!c.intact);
        QCOMPARE(c.why, std::string("hash mithnah.exe"));
        writeTreeFile(update, "staging/files/mithnah.exe", kExe);
        QVERIFY(checkStaged(goodFull(), ctxFor("1.0.0"), update).intact);
        writeTreeFile(update, "staging/files/extra.dll", "x");
        QCOMPARE(checkStaged(goodFull(), ctxFor("1.0.0"), update).why, std::string("files"));
        QVERIFY(QFile::remove(update + "/staging/files/extra.dll"));
        writeTreeFile(update, "staging/other.txt", "x");
        QCOMPARE(checkStaged(goodFull(), ctxFor("1.0.0"), update).why, std::string("files"));
        QVERIFY(QFile::remove(update + "/staging/other.txt"));
        QVERIFY(QFile::remove(update + "/staging/files/lib/qt.dll"));
        QCOMPARE(checkStaged(goodFull(), ctxFor("1.0.0"), update).why, std::string("files"));
        writeTreeFile(update, "staging/files/lib/qt.dll", kDll);
        const QByteArray descriptor = readAll(update + "/staging/staging.txt");
        writeTreeFile(update, "staging/staging.txt", descriptor + "\n");
        QCOMPARE(checkStaged(goodFull(), ctxFor("1.0.0"), update).why, std::string("descriptor"));
        writeTreeFile(update, "staging/staging.txt", descriptor);
        QVERIFY(checkStaged(goodFull(), ctxFor("1.0.0"), update).intact);
        // a barred version (bad-versions.txt read here too) and a package that fails checks 1 to 6 are never "intact"
        writeTreeFile(update, "bad-versions.txt", "mithnah-bad-versions 1\n1.1.0\n");
        QCOMPARE(checkStaged(goodFull(), ctxFor("1.0.0"), update).why, std::string("package ") + errors::kBadVersion);
        QVERIFY(QFile::remove(update + "/bad-versions.txt"));
        QCOMPARE(checkStaged(goodFull(), ctxFor("1.1.0"), update).why, std::string("package ") + errors::kNotNewer);
    }

    void rejectsTamperedManifest() {
        const QString p = path("tampered-manifest.mup");
        const QByteArray manifest = toJson(manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}));
        const QByteArray sig = ed25519Sign(testSeed("test-key-a"), manifest);
        QByteArray changed = manifest;
        changed.replace("1.1.0", "1.1.1");
        writeZip(p, {{kManifestEntry, changed}, {kSignatureEntry, sig}, {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.0.0"))), std::string(errors::kBadSignature));
    }

    void rejectsBadSignature() {
        const QString wrongKey = path("wrong-key.mup");
        writePackage(wrongKey, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}},
                     testSeed("test-key-b"));
        QCOMPARE(codeOf(verifyPackage(wrongKey, ctxFor("1.0.0"))), std::string(errors::kBadSignature));
        const QByteArray manifest = toJson(manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}));
        QByteArray sig = ed25519Sign(testSeed("test-key-a"), manifest);
        sig[63] = static_cast<char>(sig[63] ^ 0x01);
        const QString flipped = path("flipped.mup");
        writeZip(flipped, {{kManifestEntry, manifest}, {kSignatureEntry, sig}, {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(flipped, ctxFor("1.0.0"))), std::string(errors::kBadSignature));
        const QString shortSig = path("short-sig.mup");
        writeZip(shortSig, {{kManifestEntry, manifest}, {kSignatureEntry, sig.left(63)}, {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(shortSig, ctxFor("1.0.0"))), std::string(errors::kBadSignature));
        const QString unsignedPkg = path("unsigned.mup");
        writeZip(unsignedPkg, {{kManifestEntry, manifest}, {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(unsignedPkg, ctxFor("1.0.0"))), std::string(errors::kUnsigned));
    }

    void rejectsDowngradeSameAndBadVersion() {
        const QString p = goodFull();
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.2.0"))), std::string(errors::kNotNewer));   // downgrade
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.1.0"))), std::string(errors::kNotNewer));   // same version
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("10.0.0"))), std::string(errors::kNotNewer));  // numeric, not string compare
        VerifyContext c = ctxFor("1.0.0");
        c.badVersions.push_back(Version{1, 1, 0});
        QCOMPARE(codeOf(verifyPackage(p, c)), std::string(errors::kBadVersion));
    }

    void delta_data() {
        QTest::addColumn<QString>("installed");
        QTest::addColumn<bool>("tamperBase");
        QTest::addColumn<bool>("dropBase");
        QTest::addColumn<QString>("expected");
        QTest::newRow("fits") << "1.0.0" << false << false << "ok";
        QTest::newRow("other base version") << "1.0.1" << false << false << errors::kWrongBase;
        QTest::newRow("base file modified") << "1.0.0" << true << false << errors::kWrongBase;
        QTest::newRow("base file missing") << "1.0.0" << false << true << errors::kWrongBase;
    }
    void delta() {
        QFETCH(QString, installed);
        QFETCH(bool, tamperBase);
        QFETCH(bool, dropBase);
        QFETCH(QString, expected);
        QTemporaryDir app;
        writeTreeFile(app.path(), "mithnah.exe", "old exe");
        writeTreeFile(app.path(), "lib/qt.dll", tamperBase ? kDll + "!" : kDll);
        if (dropBase) QFile::remove(app.filePath("lib/qt.dll"));
        const QString p = path("delta.mup");
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry("lib/qt.dll", kDll, "base")}, "1.0.0"),
                     {{"mithnah.exe", kExe}});
        QCOMPARE(QString::fromStdString(codeOf(verifyPackage(p, ctxFor(installed, app.path())))), expected);
    }

    void deltaWithoutAppDirRefused() {
        const QString p = path("delta-noapp.mup");
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry("lib/qt.dll", kDll, "base")}, "1.0.0"),
                     {{"mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.0.0"))), std::string(errors::kWrongBase));
    }

    void manifestPathTraversal_data() {
        QTest::addColumn<QString>("bad");
        QTest::newRow("dotdot") << "../evil.exe";
        QTest::newRow("dotdot inside") << "lib/../../evil.exe";
        QTest::newRow("dot") << "./mithnah.exe";
        QTest::newRow("absolute") << "/etc/passwd";
        QTest::newRow("drive letter") << "C:/Windows/evil.dll";
        QTest::newRow("drive relative") << "C:evil.dll";
        QTest::newRow("UNC") << "//server/share/evil.dll";
        QTest::newRow("backslash UNC") << "\\\\server\\share\\evil.dll";
        QTest::newRow("backslash dotdot") << "..\\evil.exe";
        QTest::newRow("ADS") << "mithnah.exe:evil";
        QTest::newRow("ADS stream type") << "mithnah.exe::$DATA";
        QTest::newRow("empty segment") << "lib//qt.dll";
        QTest::newRow("trailing dot") << "mithnah.exe.";
        QTest::newRow("trailing space") << "mithnah.exe ";
        QTest::newRow("device") << "lib/CON.txt";
        QTest::newRow("device lower") << "nul";
        QTest::newRow("device, space before the extension") << "lib/CON .txt";
        QTest::newRow("console device") << "conin$";
        QTest::newRow("console device out") << "lib/CONOUT$.log";
        QTest::newRow("device, superscript digit") << QStringLiteral("COM\u00B9.txt");
        QTest::newRow("short name") << "MITHNA~1.EXE";
        QTest::newRow("control char") << QStringLiteral("a\nb");
        QTest::newRow("empty") << "";
    }
    void manifestPathTraversal() {
        QFETCH(QString, bad);
        const QString p = path("traversal.mup");
        // Signed by the trusted key: the path rules must hold even for a validly signed manifest.
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry(bad, kExe)}), {{"mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.0.0"))), std::string(errors::kBadPath));
        QCOMPARE(validatePackagePath(bad).error().code, std::string(errors::kBadPath));
    }

    void goodPathsPass() {
        for (const QString& ok : {QStringLiteral("mithnah.exe"), QStringLiteral("platforms/qwindows.dll"), QStringLiteral("content/دعاء كميل.json"),
                                  QStringLiteral("a.b.c"), QStringLiteral("COM10.txt"), QStringLiteral("console.dll"), QStringLiteral("~x")}) {
            QVERIFY2(validatePackagePath(ok).ok(), qPrintable(ok));
        }
    }

    // U+FEFF first in a name: the zip's reader keeps it (path_rules.cpp), Qt 5.15's JSON reader drops it from the start of a string, so the manifest and
    // the zip name two files and the package is refused whole. The builder takes ASCII names only, so no package of ours has one.
    void byteOrderMarkInAName() {
        const QString p = path("bom.mup");
        const QString name = QString(QChar(0xFEFF)) + QStringLiteral("a.txt");
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry(name, kExe)}), {{"mithnah.exe", kExe}, {name, kExe}});
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
    }

    void caseCollisionsAndFileDirConflicts() {
        const QString p = path("collide.mup");
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("Mithnah.exe", kExe), fileEntry("mithnah.EXE", kExe)}),
                     {{"Mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(p, ctxFor("1.0.0"))), std::string(errors::kBadPath));
        // The same collision among zip entries is refused before the manifest is even read.
        const QString pz = path("collide-zip.mup");
        writePackage(pz, manifestObject("1.1.0", QJsonArray{fileEntry("Mithnah.exe", kExe)}), {{"Mithnah.exe", kExe}, {"mithnah.EXE", kExe}});
        QCOMPARE(codeOf(verifyPackage(pz, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
        const QString p2 = path("filedir.mup");
        writePackage(p2, manifestObject("1.1.0", QJsonArray{fileEntry("lib", kExe), fileEntry("lib/x.dll", kExe)}),
                     {{"lib", kExe}, {"lib/x.dll", kExe}});
        QCOMPARE(codeOf(verifyPackage(p2, ctxFor("1.0.0"))), std::string(errors::kBadPath));
        // One directory spelled two ways (reviewer B, I3): one folder on Windows, so the launcher could never verify the tree it built.
        for (const auto& pair : {std::pair<const char*, const char*>{"Plugins/a.dll", "plugins/b.dll"},
                                 {"x/Sub/1/a", "x/sub/2/b"}, {"\u00C9t\u00E9/a", "\u00E9t\u00E9/b"}}) {
            const QString a = QString::fromUtf8(pair.first), b = QString::fromUtf8(pair.second);
            const QString p3 = path("dircase.mup");
            writePackage(p3, manifestObject("1.1.0", QJsonArray{fileEntry(a, kExe), fileEntry(b, kExe)}), {{a, kExe}, {b, kExe}});
            QCOMPARE(codeOf(verifyPackage(p3, ctxFor("1.0.0"))), std::string(errors::kBadPath));
        }
        const QString p4 = path("dirsame.mup");
        writePackage(p4, manifestObject("1.1.0", QJsonArray{fileEntry("Plugins/a", kExe), fileEntry("Plugins/b", kExe), fileEntry("x/Plugins/c", kExe)}),
                     {{"Plugins/a", kExe}, {"Plugins/b", kExe}, {"x/Plugins/c", kExe}});
        QVERIFY(verifyPackage(p4, ctxFor("1.0.0")).ok());
    }

    void zipEntryTraversal_data() {
        QTest::addColumn<QByteArray>("placeholder");
        QTest::addColumn<QByteArray>("planted");
        QTest::addColumn<QString>("expected");
        QTest::newRow("files/../") << QByteArray("files/XX/evil.exe") << QByteArray("files/../evil.exe") << errors::kBadPath;
        QTest::newRow("top-level ../") << QByteArray("XX/evil.exe") << QByteArray("../evil.exe") << errors::kBadPath;
        QTest::newRow("absolute") << QByteArray("Xetc/passwd") << QByteArray("/etc/passwd") << errors::kBadPath;
        QTest::newRow("drive") << QByteArray("files/CX/evil.dll") << QByteArray("files/C:/evil.dll") << errors::kBadPath;
        QTest::newRow("backslash") << QByteArray("files/XXXevil.dll") << QByteArray("files/..\\evil.dll") << errors::kBadPath;
        QTest::newRow("ADS") << QByteArray("files/mithnah.exeXevil") << QByteArray("files/mithnah.exe:evil") << errors::kBadPath;
        QTest::newRow("unknown entry") << QByteArray("notes.txt") << QByteArray("notes.txt") << errors::kPackageMismatch;
    }
    void zipEntryTraversal() {
        QFETCH(QByteArray, placeholder);
        QFETCH(QByteArray, planted);
        QFETCH(QString, expected);
        const QString p = path("zip-traversal.mup");
        const QByteArray manifest = toJson(manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}));
        writeZip(p, {{kManifestEntry, manifest}, {kSignatureEntry, ed25519Sign(testSeed("test-key-a"), manifest)},
                     {"files/mithnah.exe", kExe}, {placeholder, "payload"}});
        if (placeholder != planted) replaceInFile(p, placeholder, planted);
        QCOMPARE(QString::fromStdString(codeOf(verifyPackage(p, ctxFor("1.0.0")))), expected);
    }

    void payloadSetMustMatch() {
        const QByteArray manifest = toJson(manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry("lib/qt.dll", kDll)}));
        const QByteArray sig = ed25519Sign(testSeed("test-key-a"), manifest);
        const QString missing = path("missing.mup");
        writeZip(missing, {{kManifestEntry, manifest}, {kSignatureEntry, sig}, {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(missing, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
        const QString extra = path("extra.mup");
        writeZip(extra, {{kManifestEntry, manifest}, {kSignatureEntry, sig}, {"files/mithnah.exe", kExe}, {"files/lib/qt.dll", kDll},
                         {"files/evil.dll", "x"}});
        QCOMPARE(codeOf(verifyPackage(extra, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
        const QString dup = path("dup.mup");
        writeZip(dup, {{kManifestEntry, manifest}, {kSignatureEntry, sig}, {"files/mithnah.exe", kExe}, {"files/lib/qt.dll", kDll},
                       {"files/mithnah.exe", kExe}});
        QCOMPARE(codeOf(verifyPackage(dup, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
        const QString dupManifest = path("dup-manifest.mup");
        writeZip(dupManifest, {{kManifestEntry, manifest}, {kSignatureEntry, sig}, {kManifestEntry, manifest}});
        QCOMPARE(codeOf(verifyPackage(dupManifest, ctxFor("1.0.0"))), std::string(errors::kPackageMismatch));
    }

    void malformedManifestsAndArchives() {
        auto signedWith = [this](const QByteArray& manifest, const char* name) {
            const QString p = path(QLatin1String(name));
            writeZip(p, {{kManifestEntry, manifest}, {kSignatureEntry, ed25519Sign(testSeed("test-key-a"), manifest)}, {"files/mithnah.exe", kExe}});
            return QString::fromStdString(codeOf(verifyPackage(p, ctxFor("1.0.0"))));
        };
        QJsonObject m = manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)});
        QCOMPARE(signedWith("not json", "m1.mup"), QString(errors::kBadManifest));
        QJsonObject unknown = m;
        unknown.insert("extra", 1);
        QCOMPARE(signedWith(toJson(unknown), "m2.mup"), QString(errors::kBadManifest));
        QJsonObject product = m;
        product.insert("product", "other");
        QCOMPARE(signedWith(toJson(product), "m3.mup"), QString(errors::kWrongProduct));
        QJsonObject fmt = m;
        fmt.insert("format", 2);
        QCOMPARE(signedWith(toJson(fmt), "m4.mup"), QString(errors::kBadManifest));
        QJsonObject fullWithBase = manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe, "base")});
        QCOMPARE(signedWith(toJson(fullWithBase), "m5.mup"), QString(errors::kBadManifest));
        QJsonObject f = fileEntry("mithnah.exe", kExe);
        f.insert("size", 1.5);
        QCOMPARE(signedWith(toJson(manifestObject("1.1.0", QJsonArray{f})), "m6.mup"), QString(errors::kBadManifest));
        QJsonObject h = fileEntry("mithnah.exe", kExe);
        h.insert("sha512", h.value("sha512").toString().toUpper());
        QCOMPARE(signedWith(toJson(manifestObject("1.1.0", QJsonArray{h})), "m7.mup"), QString(errors::kBadManifest));
        QCOMPARE(signedWith(toJson(manifestObject("1.1", QJsonArray{fileEntry("mithnah.exe", kExe)})), "m8.mup"), QString(errors::kBadManifest));
        QCOMPARE(signedWith(toJson(manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}, "1.2.0")), "m9.mup"),
                 QString(errors::kBadManifest));  // delta base newer than version

        const QString garbage = path("garbage.mup");
        QFile g(garbage);
        QVERIFY(g.open(QIODevice::WriteOnly));
        g.write(QByteArray(1000, 'z'));
        g.close();
        QCOMPARE(codeOf(verifyPackage(garbage, ctxFor("1.0.0"))), std::string(errors::kNotAPackage));
        QCOMPARE(codeOf(verifyPackage(path("does-not-exist.mup"), ctxFor("1.0.0"))), std::string(errors::kOpenFailed));
        // Truncated archive.
        const QString good = goodFull("trunc-src.mup");
        QByteArray bytes = readAll(good);
        const QString trunc = path("trunc.mup");
        QFile t(trunc);
        QVERIFY(t.open(QIODevice::WriteOnly));
        t.write(bytes.left(bytes.size() / 2));
        t.close();
        QCOMPARE(codeOf(verifyPackage(trunc, ctxFor("1.0.0"))), std::string(errors::kNotAPackage));
    }

    void cancelStops() {
        std::atomic<bool> cancel{true};
        VerifyContext c = ctxFor("1.0.0");
        c.cancel = &cancel;
        QCOMPARE(codeOf(verifyPackage(goodFull(), c)), std::string(errors::kCancelled));
    }

    void stagesFullPackage() {
        QTemporaryDir root;
        const QString update = root.filePath("update");
        writeTreeFile(update, "staging.tmp/files/leftover.dll", "from a power cut");
        auto r = stagePackage(goodFull(), ctxFor("1.0.0"), update);
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(readAll(update + "/staging/files/mithnah.exe"), kExe);
        QCOMPARE(readAll(update + "/staging/files/lib/qt.dll"), kDll);
        const QByteArray expected = "mithnah-staging 1\nversion 1.1.0\nfile " + sha512Hex(kExe) + " " + QByteArray::number(kExe.size()) +
                                    " mithnah.exe\nfile " + sha512Hex(kDll) + " " + QByteArray::number(kDll.size()) + " lib/qt.dll\n";
        QCOMPARE(readAll(update + "/staging/staging.txt"), expected);
        QVERIFY(!QFile::exists(update + "/staging.tmp"));
        QVERIFY(!QFile::exists(update + "/staging/files/leftover.dll"));
        auto staged = readStaged(update);
        QVERIFY(staged.ok() && staged.value().has_value());
        QCOMPARE(staged.value()->version, (Version{1, 1, 0}));
    }

    // Ruling 99: a power cut right after staging must not leave a staging\ full of zeros. Every file, then every folder, is flushed to the disk
    // before the rename publishes it; the rename itself afterwards. A flush that fails publishes nothing and keeps what was staged before.
    void everythingIsOnTheDiskBeforeStagingIsPublished() {
        const QString p = path("durable.mup");
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("a/b/c.dll", kDll), fileEntry("mithnah.exe", kExe)}),
                     {{"a/b/c.dll", kDll}, {"mithnah.exe", kExe}});
        const QStringList want{"flush staging.tmp/files/a/b/c.dll", "flush staging.tmp/files/mithnah.exe", "flush staging.tmp/staging.txt",
                               "sync staging.tmp/files/a/b", "sync staging.tmp/files/a", "sync staging.tmp/files", "sync staging.tmp", "sync ."};
        {
            QTemporaryDir root;
            const QString update = root.filePath("update");
            RecordingOps ops(update);
            auto r = stagePackage(p, ctxFor("1.0.0"), update, ops);
            QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
            QCOMPARE(ops.log, want);
            QVERIFY(!ops.afterPublishing);
            QCOMPARE(readAll(update + "/staging/files/a/b/c.dll"), kDll);
        }
        for (const QString& step : want) {
            QTemporaryDir root;
            const QString update = root.filePath("update");
            writeTreeFile(update, "staging/staging.txt", "the one before");
            RecordingOps ops(update);
            ops.failAt = step;
            auto r = stagePackage(p, ctxFor("1.0.0"), update, ops);
            QVERIFY(ops.log.contains(step));
            QVERIFY(!QFile::exists(update + "/staging.tmp"));
            QCOMPARE(r.ok(), step == "sync .");  // published already: whether the rename survives a cut decides nothing
            if (r.ok()) continue;
            QCOMPARE(r.error().code, std::string(errors::kIo));
            QCOMPARE(readAll(update + "/staging/staging.txt"), QByteArray("the one before"));
        }
    }

    void stagesDeltaDescriptor() {
        QTemporaryDir root;
        QTemporaryDir app;
        writeTreeFile(app.path(), "lib/qt.dll", kDll);
        const QString p = path("delta-stage.mup");
        writePackage(p, manifestObject("1.1.0", QJsonArray{fileEntry("lib/qt.dll", kDll, "base"), fileEntry("mithnah.exe", kExe)}, "1.0.0"),
                     {{"mithnah.exe", kExe}});
        auto r = stagePackage(p, ctxFor("1.0.0", app.path()), root.filePath("update"));
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        const QByteArray desc = readAll(root.filePath("update/staging/staging.txt"));
        QVERIFY(desc.startsWith("mithnah-staging 1\nversion 1.1.0\nbase 1.0.0\nfile "));
        QVERIFY(desc.contains(" lib/qt.dll\n"));  // every file of the new tree is listed ...
        QVERIFY(!QFile::exists(root.filePath("update/staging/files/lib/qt.dll")));  // ... but unchanged files are not copied
        QCOMPARE(readAll(root.filePath("update/staging/files/mithnah.exe")), kExe);
    }

    /// Rulings 611, 617: a good package of another version than the one confirmed is not staged, and what was staged before stays byte for byte.
    /// The argument is new; its red on 14fb255 is aStickSwappedDuringTheQuestionIsRefused in test_int_usb.
    void anotherVersionThanExpectedIsNotStaged_data() {
        QTest::addColumn<bool>("before");
        QTest::newRow("nothing staged") << false;
        QTest::newRow("an update staged before") << true;
    }
    void anotherVersionThanExpectedIsNotStaged() {
        QFETCH(bool, before);
        const auto tree = [](const QString& dir) {
            QMap<QString, QByteArray> out;
            QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                out.insert(f, readAll(f));
            }
            return out;
        };
        QTemporaryDir root;
        const QString update = root.filePath("update");
        if (before) QVERIFY(stagePackage(goodFull(), ctxFor("1.0.0"), update).ok());
        const auto staged = tree(update);
        QCOMPARE(staged.isEmpty(), !before);
        const QString p = path("not-confirmed.mup");
        writePackage(p, manifestObject("1.3.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}});
        for (const Version& confirmed : {Version{1, 2, 0}, Version{1, 4, 0}}) {   // older and newer than the file
            const auto r = stagePackage(p, ctxFor("1.0.0"), update, storage::platformFileOps(), confirmed);
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, std::string(errors::kNotConfirmed));
            QVERIFY(!QFile::exists(update + "/staging.tmp"));
            QCOMPARE(QFile::exists(update + "/staging"), before);
            QCOMPARE(tree(update), staged);
        }
        // a file that is refused for itself says so, whatever was confirmed
        QCOMPARE(stagePackage(p, ctxFor("1.3.0"), update, storage::platformFileOps(), Version{1, 4, 0}).error().code, std::string(errors::kNotNewer));
        QCOMPARE(tree(update), staged);
        // its own version, or none asked for
        QVERIFY(stagePackage(p, ctxFor("1.0.0"), update, storage::platformFileOps(), Version{1, 3, 0}).ok());
        QCOMPARE(readStaged(update).value()->version, (Version{1, 3, 0}));
        QVERIFY(clearStaging(update).ok());
        QVERIFY(stagePackage(p, ctxFor("1.0.0"), update).ok());
    }

    void failedStagingKeepsPreviousStagedUpdate() {
        QTemporaryDir root;
        const QString update = root.filePath("update");
        QVERIFY(stagePackage(goodFull(), ctxFor("1.0.0"), update).ok());
        const QByteArray before = readAll(update + "/staging/staging.txt");
        const QString p = path("stage-bad.mup");
        QByteArray evil = kDll;
        evil[10] = 'X';
        writePackage(p, manifestObject("1.2.0", QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry("lib/qt.dll", kDll)}),
                     {{"mithnah.exe", kExe}, {"lib/qt.dll", evil}});
        auto r = stagePackage(p, ctxFor("1.0.0"), update);
        QCOMPARE(r.error().code, std::string(errors::kHashMismatch));
        QVERIFY(!QFile::exists(update + "/staging.tmp"));  // the bad bytes never reach staging\ ...
        QCOMPARE(readAll(update + "/staging/staging.txt"), before);  // ... and the verified 1.1.0 stays staged
        QVERIFY(!QFile::exists(update + "/bad-versions.txt"));  // a bad download, not a bad version (ruling 99): the next package of 1.2.0 is welcome
        writePackage(p, manifestObject("1.2.0", QJsonArray{fileEntry("mithnah.exe", kExe), fileEntry("lib/qt.dll", kDll)}),
                     {{"mithnah.exe", kExe}, {"lib/qt.dll", kDll}});
        QVERIFY(stagePackage(p, ctxFor("1.0.0"), update).ok());
        QVERIFY(clearStaging(update).ok());
        auto staged = readStaged(update);
        QVERIFY(staged.ok() && !staged.value().has_value());
    }

    void readStagedRejectsMalformed() {
        QTemporaryDir root;
        writeTreeFile(root.path(), "staging/staging.txt", "mithnah-tree 1\nversion 1.2.0\n");
        QVERIFY(!readStaged(root.path()).ok());
        writeTreeFile(root.path(), "staging/staging.txt", "mithnah-staging 1\nversion ../x\n");
        QVERIFY(!readStaged(root.path()).ok());
        QFile::remove(root.filePath("staging/staging.txt"));
        QVERIFY(!readStaged(root.path()).ok());
    }

    // Ruling 689: the staged update as the launcher would take it. Not newer than the installed version, or barred: nothing, with the reason, and
    // staging\ is not touched (ruling 855 Q3). A malformed descriptor stays an error.
    void readStagedForFiltersWhatTheLauncherRefuses() {
        QTemporaryDir root;
        const QByteArray descriptor = "mithnah-staging 1\nversion 1.2.0\n";
        writeTreeFile(root.path(), "staging/staging.txt", descriptor);
        std::string why;
        auto r = readStagedFor(root.path(), Version{1, 1, 0}, &why);
        QVERIFY(r.ok() && r.value().has_value());
        QVERIFY(why.empty());
        for (const Version installed : {Version{1, 2, 0}, Version{1, 3, 0}}) {
            why.clear();
            r = readStagedFor(root.path(), installed, &why);
            QVERIFY(r.ok() && !r.value().has_value());
            QCOMPARE(why, std::string("not_newer"));
        }
        writeTreeFile(root.path(), "bad-versions.txt", "mithnah-bad-versions 1\n1.2.0\n");
        why.clear();
        r = readStagedFor(root.path(), Version{1, 1, 0}, &why);
        QVERIFY(r.ok() && !r.value().has_value());
        QCOMPARE(why, std::string("bad_version"));
        QCOMPARE(readAll(root.filePath("staging/staging.txt")), descriptor);   // left as it was
        writeTreeFile(root.path(), "staging/staging.txt", "garbage");
        QVERIFY(!readStagedFor(root.path(), Version{1, 1, 0}).ok());
        QVERIFY(QFile::remove(root.filePath("staging/staging.txt")) && QDir(root.filePath("staging")).removeRecursively());
        r = readStagedFor(root.path(), Version{1, 1, 0}, &why);
        QVERIFY(r.ok() && !r.value().has_value());
    }

    void badVersionsFromLauncher() {
        QTemporaryDir root;
        QVERIFY(readBadVersions(root.path()).empty());
        writeTreeFile(root.path(), "bad-versions.txt", "mithnah-bad-versions 1\n1.1.0\ngarbage\n1.3.0\n");
        const std::vector<Version> bad = readBadVersions(root.path());
        QCOMPARE(bad.size(), size_t(2));
        VerifyContext c = ctxFor("1.0.0");
        c.badVersions = bad;
        QCOMPARE(codeOf(verifyPackage(goodFull(), c)), std::string(errors::kBadVersion));
        // A damaged list still protects (ruling 48): the header does not matter, a version line does.
        writeTreeFile(root.path(), "bad-versions.txt", QByteArray("\0\0 else\r\n\r\n 1.1.0 \r\n\x01\n1.3.0", 27));
        QCOMPARE(readBadVersions(root.path()).size(), size_t(2));
        writeTreeFile(root.path(), "bad-versions.txt", "something else\n1.1\n");
        QVERIFY(readBadVersions(root.path()).empty());
    }

    void applyResultRefusals() {
        QTemporaryDir root;
        QVERIFY(!readApplyResult(root.path()).has_value());
        const QByteArray good = "mithnah-update-result 1\nresult rejected\nversion 1.1.0\nreason build.io\n";
        writeTreeFile(root.path(), "last-result.txt", good);
        QVERIFY(readApplyResult(root.path()).has_value());
        for (const QByteArray& bad : {QByteArray(), QByteArray("x"), good + "count x\n", good + "count -1\n", good + "count 1\ncount 1\n",
                                      good.left(60), QByteArray(good).replace("result 1", "result 2"), QByteArray(good).replace("rejected", "exploded"),
                                      QByteArray(good).replace("version 1.1.0", "version ")}) {
            writeTreeFile(root.path(), "last-result.txt", bad);
            QVERIFY2(!readApplyResult(root.path()).has_value(), bad.constData());
        }
    }

    // launcher/README.md section 7: "6B must not stage a version listed in bad-versions.txt", also when the caller forgot to pass it.
    void stagingReadsBadVersionsItself() {
        QTemporaryDir root;
        const QString update = root.filePath("update");
        writeTreeFile(update, "bad-versions.txt", "mithnah-bad-versions 1\n1.1.0\n");
        auto r = stagePackage(goodFull(), ctxFor("1.0.0"), update);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(errors::kBadVersion));
        QVERIFY(!QFile::exists(update + "/staging"));
    }

    void usbScanPicksNewestValid() {
        QTemporaryDir usb;
        QDir().mkpath(usb.filePath("MITHNAH"));
        QDir().mkpath(usb.filePath("other"));
        writePackage(usb.filePath("a.mup"), manifestObject("1.1.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}});
        writePackage(usb.filePath("MITHNAH/b.MUP"), manifestObject("1.3.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}});
        writePackage(usb.filePath("evil.mup"), manifestObject("9.0.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}},
                     testSeed("test-key-b"));
        writePackage(usb.filePath("other/c.mup"), manifestObject("2.0.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}});
        writeTreeFile(usb.path(), "empty.mup", "");
        writeTreeFile(usb.path(), "readme.txt", "x");
        const QStringList found = findPackageFiles({usb.path()});
        QCOMPARE(found.size(), 3);  // a.mup, evil.mup, MITHNAH/b.MUP; not other/, not empty, not .txt
        const UsbScanResult r = scanForPackages({usb.path()}, ctxFor("1.0.0"));
        QCOMPARE(r.candidates.size(), size_t(3));
        QVERIFY(r.best >= 0);
        QVERIFY(r.candidates[size_t(r.best)].path.endsWith("b.MUP"));
        int rejected = 0;
        for (const auto& c : r.candidates) {
            if (!c.result.ok()) {
                ++rejected;
                QCOMPARE(c.result.error().code, std::string(errors::kBadSignature));
            }
        }
        QCOMPARE(rejected, 1);
        QCOMPARE(scanForPackages({usb.filePath("nope")}, ctxFor("1.0.0")).best, -1);
    }

    /// More packages than are looked at: the newest name is among the sixteen, and the result says that the look stopped.
    /// On 3842c20 and 14fb255: the first sixteen by name, so 9.0.0 is never seen.
    void usbScanLooksAtTheNewestNamesFirst() {
        QTemporaryDir usb;
        const auto put = [&](const QString& name, const QString& version) {
            writePackage(usb.filePath(name), manifestObject(version, QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}});
        };
        for (int i = 1; i <= 15; ++i) put(QStringLiteral("Mithnah-0.%1.0-full.mup").arg(i), QStringLiteral("0.%1.0").arg(i));
        put("Mithnah-9.0.0-full.mup", "9.0.0");
        QVERIFY(!scanForPackages({usb.path()}, ctxFor("1.0.0")).capped);   // sixteen: all of them
        put("Mithnah-0.16.0-full.mup", "0.16.0");
        put("another-99.0.0.mup", "0.17.0");   // a high number in a foreign name does not push ours out
        const UsbScanResult r = scanForPackages({usb.path()}, ctxFor("1.0.0"));
        QVERIFY(r.capped);
        QCOMPARE(int(r.candidates.size()), int(kMaxCandidatesPerRoot));
        QVERIFY(r.best >= 0);
        QVERIFY(r.candidates[size_t(r.best)].path.endsWith("Mithnah-9.0.0-full.mup"));
    }

    /// The shadow files of macOS take no place. On 3842c20 and 14fb255 this fails on Windows, where the name does not hide a file; on Linux
    /// the folder listing leaves them out already.
    void usbScanDoesNotCountShadowFiles() {
        QTemporaryDir usb;
        for (int i = 0; i < 17; ++i) writeTreeFile(usb.path(), QStringLiteral("._Mithnah-99.%1.0-full.mup").arg(i), "shadow");
        writePackage(usb.filePath("Mithnah-9.0.0-full.mup"), manifestObject("9.0.0", QJsonArray{fileEntry("mithnah.exe", kExe)}), {{"mithnah.exe", kExe}});
        const UsbScanResult r = scanForPackages({usb.path()}, ctxFor("1.0.0"));
        QCOMPARE(r.candidates.size(), size_t(1));
        QCOMPARE(r.best, 0);
        QVERIFY(!r.capped);
    }

    /// UX-D7: a copy cut short leaves an empty file. Ours by name or folder, it is reported as refused, unopened; a foreign one is not.
    /// On 3842c20: no candidate at all.
    void usbScanReportsOurFilesOfAWrongSize() {
        QTemporaryDir usb;
        QDir().mkpath(usb.filePath("Mithnah"));
        writeTreeFile(usb.path(), "mithnah-1.1.0-full.mup", "");
        writeTreeFile(usb.path(), "Mithnah/update.mup", "");
        writeTreeFile(usb.path(), "other.mup", "");
        {
            QFile big(usb.filePath("Mithnah-9.9.9-full.MUP"));   // sparse: no real bytes are written
            QVERIFY(big.open(QIODevice::WriteOnly));
            QVERIFY(big.resize(kMaxPackageBytes + 1));
        }
        QCOMPARE(findPackageFiles({usb.path()}).size(), 0);   // nothing worth opening
        const UsbScanResult r = scanForPackages({usb.path()}, ctxFor("1.0.0"));
        QCOMPARE(r.best, -1);
        QCOMPARE(r.candidates.size(), size_t(3));
        int empty = 0, large = 0;
        for (const auto& c : r.candidates) {
            QCOMPARE(c.root, usb.path());
            QVERIFY(!c.result.ok());
            if (c.result.error().code == errors::kNotAPackage) ++empty;
            if (c.result.error().code == errors::kTooLarge) ++large;
        }
        QCOMPARE(empty, 2);
        QCOMPARE(large, 1);
    }
};

QTEST_APPLESS_MAIN(TestUpdatePackage)
#include "test_update_package.moc"
