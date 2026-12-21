// End to end: tools/update (Python: mkupdate.py, sign.py, committed TEST key) -> core/update (C++: verify, stage, feed) -> the real
// launcher apply (6A's UpdateApplier from launcher/core, over 6A's in-memory FakeFileSystem loaded from the staged files on disk).
// The applied app\ must equal the new version byte for byte, for a full and a delta package. The path and size
// rules the two share are in test_update_rules.
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include "fake_file_system.h"
#include "launcher/core/formats.h"
#include "launcher/core/update_applier.h"
#include "update/arming.h"
#include "update/feed.h"
#include "update/package.h"
#include "update/staging.h"
#include "update/update_errors.h"
#include "update_test_support.h"

using namespace mithnah;
using namespace mithnah::update;
using namespace mithnah::update::test;

namespace {

const QString kTools = QStringLiteral(MITHNAH_SOURCE_DIR "/tools/update/");
const QString kKeyA = QStringLiteral(MITHNAH_SOURCE_DIR "/tools/update/test-keys/test-key-a.key");
const QString kKeyB = QStringLiteral(MITHNAH_SOURCE_DIR "/tools/update/test-keys/test-key-b.key");

bool py(const QStringList& args, QByteArray* out = nullptr) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral(MITHNAH_PYTHON3), QStringList{QStringLiteral("-I")} + args);
    if (!p.waitForFinished(120000)) return false;
    const QByteArray o = p.readAll();
    if (out) *out = o;
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        qWarning("python failed: %s", o.constData());
        return false;
    }
    return true;
}

QMap<QString, QByteArray> tree(const QString& root) {
    QMap<QString, QByteArray> out;
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        out.insert(QDir(root).relativeFilePath(p), readAll(p));
    }
    return out;
}

void loadTree(launcher::test::FakeFileSystem& fs, const QString& diskRoot, const std::string& fakeRoot) {
    const QMap<QString, QByteArray> t = tree(diskRoot);
    for (auto it = t.cbegin(); it != t.cend(); ++it) fs.files[fakeRoot + "/" + it.key().toStdString()] = it.value().toStdString();
}

constexpr std::int64_t kNowMs = 1900000000000;
constexpr std::int64_t kUptimeMs = 7200000;

/// Runs 6A's UpdateApplier on R = {app\ = appDir, update\staging = stagedDir}; returns app\ after prepareLaunch + confirm, without
/// the launcher's own .mithnah-tree. Empty map on any failure.
QMap<QString, QByteArray> launcherApply(const QString& appDir, const QString& stagedDir, QString* treeVersion = nullptr) {
    launcher::test::FakeFileSystem fs;
    loadTree(fs, appDir, "/R/app");
    loadTree(fs, stagedDir, "/R/update/staging");
    // Armed the way the app does it; the launcher reads the marker 2 s later.
    const QString updateDir = QFileInfo(stagedDir).absolutePath();
    if (!armStagedUpdate(updateDir, common::FakeClock(common::UtcMs{kNowMs}), kUptimeMs).ok()) return {};
    fs.files["/R/update/armed"] = readAll(updateDir + "/armed").toStdString();
    launcher::UpdateApplier applier(fs, "/R", "/D", {}, [] { return launcher::ArmClock{kNowMs + 2000, kUptimeMs + 2000}; });
    auto mode = applier.prepareLaunch();
    if (!mode.ok() || mode.value() != launcher::LaunchMode::Trial) {
        qWarning("launcher prepareLaunch: %s", mode.ok() ? "not a trial" : mode.error().message.c_str());
        return {};
    }
    if (!applier.confirm().ok()) return {};
    if (fs.exists("/R/update/staging")) return {};
    QMap<QString, QByteArray> out;
    const std::string prefix = "/R/app/";
    for (const auto& kv : fs.files) {
        if (kv.first.compare(0, prefix.size(), prefix) != 0) continue;
        const std::string rel = kv.first.substr(prefix.size());
        if (rel == ".mithnah-tree") {
            auto m = launcher::parseManifest(kv.second, launcher::ManifestKind::Tree);
            if (treeVersion && m.ok()) *treeVersion = QString::fromStdString(m.value().version);
            continue;
        }
        out.insert(QString::fromStdString(rel), QByteArray::fromStdString(kv.second));
    }
    return out;
}

}  // namespace

class TestUpdateRoundtrip : public QObject {
    Q_OBJECT

private:
    QTemporaryDir tmp_;
    QString v1_, v2_;

private slots:
    void initTestCase() {
        if (QStringLiteral(MITHNAH_PYTHON3).isEmpty()) QSKIP("no Python 3 interpreter found at configure time");
        v1_ = tmp_.filePath("v1");
        v2_ = tmp_.filePath("v2");
        writeTreeFile(v1_, "mithnah.exe", "exe 1.0.0");
        writeTreeFile(v1_, "Qt5Core.dll", QByteArray(300000, 'q'));
        writeTreeFile(v1_, "platforms/qwindows.dll", "platform");
        writeTreeFile(v1_, "obsolete.dll", "gone in 1.1.0");
        writeTreeFile(v2_, "mithnah.exe", "exe 1.1.0 (bigger)");
        writeTreeFile(v2_, "Qt5Core.dll", QByteArray(300000, 'q'));
        writeTreeFile(v2_, "platforms/qwindows.dll", "platform");
        writeTreeFile(v2_, "content/duas.json", "{\"a\":1}");
    }

    void fullPackageFromPython() {
        const QString mup = tmp_.filePath("full.mup");
        QVERIFY(py({kTools + "mkupdate.py", "full", "--app-dir", v2_, "--version", "1.1.0", "--out", mup}));
        VerifyContext ctx;
        ctx.trusted = trustA();
        ctx.installed = Version{1, 0, 0};
        QCOMPARE(verifyPackage(mup, ctx).error().code, std::string(errors::kUnsigned));  // CI output is unsigned (ruling 14)
        QVERIFY(py({kTools + "sign.py", "--key", kKeyA, "--mup", mup}));
        auto v = verifyPackage(mup, ctx);
        QVERIFY2(v.ok(), v.ok() ? "" : v.error().message.c_str());
        QCOMPARE(v.value().manifest.files.size(), size_t(4));
        const QString staging = tmp_.filePath("staging-full");
        auto s = stagePackage(mup, ctx, staging);
        QVERIFY(s.ok());
        QString applied;
        QCOMPARE(launcherApply(v1_, s.value().dir, &applied), tree(v2_));
        QCOMPARE(applied, QStringLiteral("1.1.0"));
        // Re-signed by the untrusted test key B: refused.
        QVERIFY(py({kTools + "sign.py", "--key", kKeyB, "--mup", mup}));
        QCOMPARE(verifyPackage(mup, ctx).error().code, std::string(errors::kBadSignature));
    }

    void deltaPackageFromPython() {
        const QString mup = tmp_.filePath("delta.mup");
        QVERIFY(py({kTools + "mkupdate.py", "delta", "--app-dir", v2_, "--base-dir", v1_, "--base-version", "1.0.0", "--version", "1.1.0",
                    "--out", mup, "--key", kKeyA}));
        VerifyContext ctx;
        ctx.trusted = trustA();
        ctx.installed = Version{1, 0, 0};
        ctx.installedAppDir = v1_;
        const QString staging = tmp_.filePath("staging-delta");
        auto s = stagePackage(mup, ctx, staging);
        QVERIFY2(s.ok(), s.ok() ? "" : s.error().message.c_str());
        QVERIFY(!QFile::exists(s.value().dir + "/files/Qt5Core.dll"));  // unchanged: not shipped
        QCOMPARE(launcherApply(v1_, s.value().dir), tree(v2_));  // obsolete.dll gone, content/duas.json new
        // Same delta on another base: refused.
        ctx.installed = Version{1, 0, 1};
        QCOMPARE(verifyPackage(mup, ctx).error().code, std::string(errors::kWrongBase));
        ctx.installed = Version{1, 0, 0};
        writeTreeFile(tmp_.filePath("v1-modified"), "mithnah.exe", "x");
        ctx.installedAppDir = tmp_.filePath("v1-modified");
        QCOMPARE(verifyPackage(mup, ctx).error().code, std::string(errors::kWrongBase));
    }

    // The marker written by core/update is the one the launcher reads, field for field.
    void armedMarkerAgreesWithTheLauncher() {
        const QString up = tmp_.filePath("arming");
        const common::FakeClock clock(common::UtcMs{kNowMs}, 10800);  // the offset must not matter
        QCOMPARE(armStagedUpdate(up, clock, kUptimeMs).error().code, std::string(errors::kNoPackage));
        QVERIFY(!QFile::exists(up + "/armed"));
        writeTreeFile(up, "staging/staging.txt", "mithnah-staging 1\nversion 1.1.0\nfile x\n");
        QVERIFY(armStagedUpdate(up, clock, kUptimeMs).ok());
        auto marker = launcher::parseArmedMarker(readAll(up + "/armed").toStdString());
        QVERIFY(marker.ok());
        QCOMPARE(marker.value().version, std::string("1.1.0"));
        QCOMPARE(marker.value().utcMs, kNowMs);
        QCOMPARE(marker.value().uptimeMs, kUptimeMs);
        // Armed again: replaced. Staging unreadable: the old marker does not survive the failed call.
        QVERIFY(armStagedUpdate(up, clock, kUptimeMs + 5).ok());
        QCOMPARE(launcher::parseArmedMarker(readAll(up + "/armed").toStdString()).value().uptimeMs, kUptimeMs + 5);
        writeTreeFile(up, "staging/staging.txt", "garbage");
        QCOMPARE(armStagedUpdate(up, clock, kUptimeMs).error().code, std::string(errors::kIo));
        QVERIFY(!QFile::exists(up + "/armed"));
        writeTreeFile(up, "armed", "x");
        QVERIFY(disarmStagedUpdate(up).ok());
        QVERIFY(!QFile::exists(up + "/armed"));
        QVERIFY(disarmStagedUpdate(up).ok());
        QCOMPARE(QDir(up).entryList(QDir::Files).size(), 0);  // no temp file left
    }

    // Ruling 689: with the installed version given, no marker is written for a staged version the launcher would refuse.
    void noMarkerForAVersionTheLauncherRefuses() {
        const QString up = tmp_.filePath("arming-refused");
        const common::FakeClock clock(common::UtcMs{kNowMs}, 10800);
        writeTreeFile(up, "staging/staging.txt", "mithnah-staging 1\nversion 1.1.0\nfile x\n");
        QCOMPARE(armStagedUpdate(up, clock, kUptimeMs, Version{1, 1, 0}).error().code, std::string(errors::kNoPackage));
        QVERIFY(!QFile::exists(up + "/armed"));
        writeTreeFile(up, "bad-versions.txt", "mithnah-bad-versions 1\n1.1.0\n");
        QCOMPARE(armStagedUpdate(up, clock, kUptimeMs, Version{1, 0, 0}).error().code, std::string(errors::kNoPackage));
        QVERIFY(!QFile::exists(up + "/armed"));
        QVERIFY(QFile::remove(up + "/bad-versions.txt"));
        QVERIFY(armStagedUpdate(up, clock, kUptimeMs, Version{1, 0, 0}).ok());
        QVERIFY(QFile::exists(up + "/armed"));
    }

    // What the launcher writes into last-result.txt is what readApplyResult() reads, value for value.
    void applyResultAgreesWithTheLauncher() {
        using Kind = ApplyResult::Kind;
        const QString up = tmp_.filePath("result");
        const struct {
            launcher::LastResult written;
            Kind kind;
        } rows[] = {{{"confirmed", "1.1.0", "-"}, Kind::Confirmed},
                    {{"rolled-back", "1.1.0", launcher::kErrTrialUnrecorded}, Kind::RolledBack},
                    {{"rejected", "unknown", launcher::kErrMalformed}, Kind::Rejected},
                    {{"rejected", "1.1.0", launcher::kErrHashMismatch, 2}, Kind::Rejected},
                    {{"base-mismatch", "1.1.0", launcher::kErrBaseMismatch}, Kind::BaseMismatch},
                    {{"postponed", "1.1.0", launcher::kBuildInterrupted, 3}, Kind::Postponed}};
        for (const auto& row : rows) {
            writeTreeFile(up, "last-result.txt", QByteArray::fromStdString(launcher::serializeLastResult(row.written)));
            const auto read = readApplyResult(up);
            QVERIFY2(read.has_value(), row.written.result.c_str());
            QCOMPARE(int(read->kind), int(row.kind));
            QCOMPARE(read->version.toStdString(), row.written.version);
            QCOMPARE(read->reason.toStdString(), row.written.reason);
            QCOMPARE(read->count, row.written.count);
        }
        QCOMPARE(std::string(kReasonBuildInterrupted), std::string(launcher::kBuildInterrupted));
    }

    // The two readers of bad-versions.txt agree on damaged lists as well.
    void badListAgreesWithTheLauncher() {
        const QString up = tmp_.filePath("badlist");
        for (const QByteArray& text : {QByteArray("mithnah-bad-versions 1\n1.1.0\n1.3.0\n"), QByteArray("mithnah-bad-versions 1\r\n\r\n1.1.0\r\n"),
                                       QByteArray("damaged\n1.1.0\ngarbage\n 1.2.0 \n"), QByteArray("\0\0\n1.1.0\n\0", 10), QByteArray("1.1\nunknown\n"),
                                       QByteArray()}) {
            writeTreeFile(up, "bad-versions.txt", text);
            std::vector<std::string> here;
            for (const Version& v : readBadVersions(up)) here.push_back(versionToString(v));
            QCOMPARE(here, launcher::parseBadVersions(text.toStdString()));
        }
    }

    // Ruling 50, end to end: the installed Qt5Core.dll was damaged after the delta was staged. The launcher refuses the delta but not the version;
    // the full package is then staged and applied, and it repairs the file.
    void damagedInstallTakesTheFullPackage() {
        const QString delta = tmp_.filePath("repair-delta.mup"), full = tmp_.filePath("repair-full.mup"), up = tmp_.filePath("repair");
        QVERIFY(py({kTools + "mkupdate.py", "delta", "--app-dir", v2_, "--base-dir", v1_, "--base-version", "1.0.0", "--version", "1.1.0",
                    "--out", delta, "--key", kKeyA}));
        QVERIFY(py({kTools + "mkupdate.py", "full", "--app-dir", v2_, "--version", "1.1.0", "--out", full, "--key", kKeyA}));
        VerifyContext ctx;
        ctx.trusted = trustA();
        ctx.installed = Version{1, 0, 0};
        ctx.installedAppDir = v1_;
        auto s = stagePackage(delta, ctx, up);
        QVERIFY(s.ok());
        launcher::test::FakeFileSystem fs;
        loadTree(fs, v1_, "/R/app");
        fs.files["/R/app/Qt5Core.dll"] = "bad sector";
        auto launch = [&] {
            (void)fs.removeTree("/R/update/staging");
            loadTree(fs, s.value().dir, "/R/update/staging");
            if (!armStagedUpdate(up, common::FakeClock(common::UtcMs{kNowMs}), kUptimeMs).ok()) return false;
            fs.files["/R/update/armed"] = readAll(up + "/armed").toStdString();
            launcher::UpdateApplier applier(fs, "/R", "/D", {}, [] { return launcher::ArmClock{kNowMs + 2000, kUptimeMs + 2000}; });
            const auto mode = applier.prepareLaunch();
            return mode.ok() && mode.value() == launcher::LaunchMode::Trial && applier.confirm().ok();
        };
        QVERIFY(!launch());
        writeTreeFile(up, "last-result.txt", QByteArray::fromStdString(fs.files["/R/update/last-result.txt"]));
        auto result = readApplyResult(up);
        QVERIFY(result.has_value());
        QCOMPARE(int(result->kind), int(ApplyResult::Kind::BaseMismatch));
        QVERIFY(!fs.files.count("/R/update/bad-versions.txt"));
        s = stagePackage(full, ctx, up);
        QVERIFY(s.ok());
        QVERIFY(launch());
        QCOMPARE(QByteArray::fromStdString(fs.files["/R/app/Qt5Core.dll"]), QByteArray(300000, 'q'));
    }

    // The builder makes ASCII paths only (rule B2), the device and the launcher take more: a package with Arabic names is still staged and applied.
    void arabicNamesAreStagedAndApplied() {
        const QString arabic = QStringLiteral("content/أدعية كميل.json");
        const QString mup = tmp_.filePath("arabic.mup");
        writePackage(mup, manifestObject(QStringLiteral("1.1.0"), QJsonArray{fileEntry(QStringLiteral("mithnah.exe"), "exe"), fileEntry(arabic, "{}")}),
                     {{QStringLiteral("mithnah.exe"), "exe"}, {arabic, "{}"}});
        VerifyContext ctx;
        ctx.trusted = trustA();
        ctx.installed = Version{1, 0, 0};
        auto s = stagePackage(mup, ctx, tmp_.filePath("staging-arabic"));
        QVERIFY2(s.ok(), s.ok() ? "" : s.error().message.c_str());
        const QMap<QString, QByteArray> want{{QStringLiteral("mithnah.exe"), "exe"}, {arabic, "{}"}};
        QCOMPARE(launcherApply(v1_, s.value().dir), want);
    }

    void feedFromPython() {
        const QString full = tmp_.filePath("feed-full.mup");
        const QString delta = tmp_.filePath("feed-delta.mup");
        QVERIFY(py({kTools + "mkupdate.py", "full", "--app-dir", v2_, "--version", "1.1.0", "--out", full, "--key", kKeyA}));
        QVERIFY(py({kTools + "mkupdate.py", "delta", "--app-dir", v2_, "--base-dir", v1_, "--base-version", "1.0.0", "--version", "1.1.0",
                    "--out", delta, "--key", kKeyA}));
        const QString feed = tmp_.filePath("latest.json");
        QVERIFY(py({kTools + "mkupdate.py", "latest", "--full", full, "--full-url", "https://example.invalid/full.mup", "--delta", delta,
                    "--delta-url", "https://example.invalid/delta.mup", "--out", feed, "--key", kKeyA}));
        auto f = parseSignedFeed(readAll(feed), readAll(feed + ".sig"), trustA());
        QVERIFY2(f.ok(), f.ok() ? "" : f.error().message.c_str());
        auto choice = choosePackage(f.value(), Version{1, 0, 0}, {});
        QVERIFY(choice.ok());
        QCOMPARE(choice.value().kind, PackageKind::Delta);
        QCOMPARE(choice.value().sha512.toHex(), sha512Hex(readAll(delta)));
        QCOMPARE(choice.value().size, QFileInfo(delta).size());
    }
};

QTEST_GUILESS_MAIN(TestUpdateRoundtrip)
#include "test_update_roundtrip.moc"
