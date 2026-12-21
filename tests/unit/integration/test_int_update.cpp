// The update controller (app/integration/update_controller.h) on a real folder: what last-result.txt makes it do, the three back-offs, arming
// at most once per night, exit 75 and 76 only with a launcher, update.auto, packages that fail their own manifest, and (with packages signed
// by test key A, from a stick or from a feed held in memory) what a good, a refused and an ill-fitting package change.
#include <QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <algorithm>
#include <optional>
#include <utility>

#include "common/clock.h"
#include "launcher/client/exit_codes.h"
#include "log/logger.h"
#include "integration/update_controller.h"
#include "update/update_errors.h"
#include "update/http_client.h"
#include "storage/file_ops.h"
#include "update/arming.h"
#include "update/staging.h"
#include "../update/update_test_support.h"

using namespace mithnah;
using namespace mithnah::integration;

namespace {

void write(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) qFatal("cannot write %s", qPrintable(path));
    f.write(bytes);
}

QByteArray result(const char* kind, const char* version, const char* reason, int count = -1) {
    QByteArray b = QByteArray("mithnah-update-result 1\nresult ") + kind + "\nversion " + version + "\nreason " + reason + "\n";
    if (count >= 0) b += "count " + QByteArray::number(count) + "\n";
    return b;
}

struct Idle final : update::ActivityView {
    bool slideshowOpen() const override { return slideshow; }
    bool trackerOpen() const override { return tracker; }
    bool slideshow = false;
    bool tracker = false;
};

constexpr common::UtcMs kBuild{1796000000000LL};
constexpr std::int64_t kHour = 3600LL * 1000;

/// One start of the app: a controller over the same folders.
struct Start {
    QTemporaryDir& root;
    common::FakeClock clock{common::UtcMs{1797200000000}, 10800};
    storage::DurableFiles files{storage::platformFileOps()};
    storage::DurableFiles* ledgerFiles = &files;   // a test may put a bad disk under the ledger
    Idle idle;
    std::vector<int> exits;
    bool launcher = true;
    Version installed{1, 0, 0};
    QString holder;   // what holds the screen (ruling 432); not empty: mayExit says no
    bool autoOn = true;
    int hour = 2;   // 02:30, inside the window
    std::vector<common::UtcMs> prayers;   // empty: the times are unknown
    std::optional<common::UtcMs> wall;    // the wall's time when a correction sets it apart from `clock` (Windows); empty: the same
    bool timeTrusted = true;              // false: in Doubt or Unset
    update::ClockHold hold = update::ClockHold::None;
    std::int64_t uptime = 0;
    std::function<bool()> noteDrawn;      // ruling 815: the wall draws the update's row now; null: always
    log::Logger* logger = nullptr;
    update::TrustedKeys trusted;   // empty: every package is refused
    QString feedUrl;               // empty: no online check
    storage::FileOps* ops = nullptr;
    std::function<std::unique_ptr<update::HttpClient>()> http;
    std::function<void(std::function<void()>)> runAsync = [](std::function<void()> work) { work(); };
    std::vector<UsbStagingEnd> ends;   // what stageFromUsb answered
    std::unique_ptr<UpdateController> c;

    explicit Start(QTemporaryDir& r) : root(r) {}
    common::UtcMs wallNow() const { return wall ? *wall : clock.nowUtc(); }
    QString updateDir() const { return root.filePath(QStringLiteral("update")); }
    UpdateController& make() {
        UpdateDeps d;
        d.updateDir = updateDir();
        d.appDir = root.filePath(QStringLiteral("app"));
        d.stateFile = root.filePath(QStringLiteral("data/update-state.json"));
        d.downloadDir = root.filePath(QStringLiteral("update/downloads"));
        d.installed = installed;
        d.trusted = trusted;
        d.feedUrl = feedUrl;
        d.http = http;
        d.files = ledgerFiles;
        d.ops = ops;
        d.logger = logger;
        d.osClock = &clock;
        d.uptimeMs = [] { return std::int64_t(1000); };
        d.monotonicMs = [this] { return uptime; };
        d.autoEnabled = [this] { return autoOn; };
        d.buildTime = kBuild;
        d.graceNow = [this] { return timeTrusted ? std::optional<common::UtcMs>(wallNow()) : std::nullopt; };
        d.quietNow = [this] {
            update::QuietInputs in;
            in.now = wallNow();
            in.localNow = common::CivilDateTime{common::CivilDate{2026, 12, 13}, hour, 30, 0};
            in.prayers = prayers;
            in.clock = hold;
            return std::optional<update::QuietInputs>(in);
        };
        d.noteDrawn = noteDrawn;
        d.activity = &idle;
        d.mayExit = [this] { return launcher && holder.isEmpty(); };
        d.screenHolder = [this] { return holder; };
        d.installsHere = [this] { return launcher; };
        d.onlySettingsHold = [this] { return holder == QLatin1String("settings") && !idle.slideshow; };
        d.exit = [this](int code) { exits.push_back(code); };
        d.runAsync = runAsync;
        QDir().mkpath(root.filePath(QStringLiteral("data")));
        c = std::make_unique<UpdateController>(std::move(d));
        QObject::connect(c.get(), &UpdateController::usbStagingEnded, c.get(), [this](const UsbStagingEnd& end) { ends.push_back(end); });
        return *c;
    }
    void stage(const char* version) { write(updateDir() + QStringLiteral("/staging/staging.txt"), QByteArray("mithnah-staging 1\nversion ") + version + "\n"); }
    bool armed() const { return QFile::exists(updateDir() + QStringLiteral("/armed")); }
    void lastResult(const QByteArray& b) { write(updateDir() + QStringLiteral("/last-result.txt"), b); }
    void settle() { QCoreApplication::processEvents(); QCoreApplication::processEvents(); }
};

const QString kFeedUrl = QStringLiteral("https://example.invalid/latest.json");

/// The update site, in memory: what it serves and what was asked of it. A URL it does not serve is a PC without internet.
struct Site {
    QMap<QString, QByteArray> files;
    QStringList asked;
    int checks() const { return asked.count(kFeedUrl); }
};
struct SiteClient final : update::HttpClient {
    explicit SiteClient(Site& s) : site(s) {}
    common::Result<void> get(const update::HttpGet& request, update::HttpSink& sink) override {
        site.asked << request.url;
        // an endless "check again" ends here, as a failed count and not as a test that never returns
        if (!site.files.contains(request.url) || site.checks() > 8) return common::Error{update::errors::kTransport, "offline"};
        const QByteArray body = site.files.value(request.url);
        update::HttpResponseHead head;
        head.status = 200;
        head.contentLength = body.size();
        if (!sink.onHead(head) || !sink.onData(body.constData(), static_cast<size_t>(body.size()))) return common::Error{update::errors::kCancelled, "stopped"};
        return {};
    }
    Site& site;
};
void connectTo(Start& s, Site& site) {
    s.trusted = update::test::trustA();
    s.feedUrl = kFeedUrl;
    s.http = [&site] { return std::unique_ptr<update::HttpClient>(new SiteClient(site)); };
}

/// A signed package of `version` in `dir`: a full one, or (`base` given) a delta that also needs the installed lib.dll, which no test installs.
QString package(const QTemporaryDir& dir, const QString& name, const QString& version, const QString& base = QString(), const QByteArray& seed = QByteArray()) {
    const QByteArray exe = "mithnah.exe " + version.toUtf8();
    QJsonArray files{update::test::fileEntry(QStringLiteral("mithnah.exe"), exe)};
    if (!base.isEmpty()) files.append(update::test::fileEntry(QStringLiteral("lib.dll"), "lib", "base"));
    const QString path = dir.filePath(name);
    update::test::writePackage(path, update::test::manifestObject(version, files, base), {{QStringLiteral("mithnah.exe"), exe}}, seed);
    return path;
}

/// The site offers `version`: `full`, and `delta` for an installed 1.0.0 when given. Signed by test key A.
void offer(Site& site, const QString& version, const QString& full, const QString& delta = QString()) {
    QJsonArray packages;
    const auto add = [&](const QString& kind, const QString& file) {
        const QByteArray bytes = update::test::readAll(file);
        const QString url = QStringLiteral("https://example.invalid/%1.mup").arg(kind);
        site.files.insert(url, bytes);
        QJsonObject p{{QStringLiteral("kind"), kind}, {QStringLiteral("url"), url}, {QStringLiteral("size"), bytes.size()},
                      {QStringLiteral("sha512"), QString::fromLatin1(update::test::sha512Hex(bytes))}};
        if (kind == QLatin1String("delta")) p.insert(QStringLiteral("baseVersion"), QStringLiteral("1.0.0"));
        packages.append(p);
    };
    add(QStringLiteral("full"), full);
    if (!delta.isEmpty()) add(QStringLiteral("delta"), delta);
    const QByteArray json = update::test::toJson(QJsonObject{{QStringLiteral("format"), 1}, {QStringLiteral("product"), QStringLiteral("mithnah")},
                                                             {QStringLiteral("version"), version}, {QStringLiteral("packages"), packages}});
    site.files.insert(kFeedUrl, json);
    site.files.insert(kFeedUrl + QStringLiteral(".sig"), update::test::ed25519Sign(update::test::testSeed("test-key-a"), json));
}

/// The platform's files; the first `failures` new files whose path holds `where` (update\staging.tmp) cannot be made.
struct BadDisk final : storage::FileOps {
    int failures = 0;
    QString where = QStringLiteral("/staging.tmp/");
    common::Result<QByteArray> readAll(const QString& p) override { return real.readAll(p); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override {
        if (p.contains(where)) ++created;
        if (failures > 0 && p.contains(where)) {
            --failures;
            return common::Error{storage::kErrNoSpace, "no space"};
        }
        return real.createTruncate(p);
    }
    common::Status replace(const QString& from, const QString& to) override {
        if (to.endsWith(where)) ++replaced;
        return real.replace(from, to);
    }
    common::Status syncDir(const QString& d) override { return real.syncDir(d); }
    common::Status remove(const QString& p) override { return real.remove(p); }
    bool exists(const QString& p) override { return real.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return real.listFiles(d); }
    void pause(int ms) override { real.pause(ms); }
    storage::FileOps& real = storage::platformFileOps();
    int replaced = 0;   ///< how many times a file whose path ends in `where` was written (the file itself, not its last-good copy)
    int created = 0;    ///< how many files were made whose path holds `where` (a failed attempt counts too)
};

/// Every file under `dir`, by its path.
QMap<QString, QByteArray> tree(const QString& dir) {
    QMap<QString, QByteArray> out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        out.insert(f, update::test::readAll(f));
    }
    return out;
}

/// The "update" lines of the log in `dir` that contain `needle`.
QStringList logLines(const QString& dir, const char* needle) {
    QFile f(QDir(dir).filePath(QStringLiteral("mithnah.log")));
    QStringList out;
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray& l : f.readAll().split('\n'))
            if (l.contains(needle)) out << QString::fromUtf8(l);
    return out;
}

void ledgerOnDisk(const QTemporaryDir& root, const UpdateLedger& l) { write(root.filePath(QStringLiteral("data/update-state.json")), renderLedger(l)); }

/// The ledger as 1.0.3 and older write it: renderLedger of this build always writes "stagedVersion" (an empty one too), so a fixture of the old form
/// must take the key out, else the controller's 1.0.3 reading (ruling 857) never runs.
QByteArray as103(const UpdateLedger& l) {
    QJsonObject o = QJsonDocument::fromJson(renderLedger(l)).object();
    o.remove(QStringLiteral("stagedVersion"));
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}
void ledger103OnDisk(const QTemporaryDir& root, const UpdateLedger& l) { write(root.filePath(QStringLiteral("data/update-state.json")), as103(l)); }

/// The same ledger with one more key, as a later version writes it (ruling 689: 1.0.4 names the version of the stamp). Written by hand, so that a test
/// compiles against a ledger that does not know the key yet.
QByteArray withKey(const QByteArray& ledger, const char* key, const QString& value) {
    QJsonObject o = QJsonDocument::fromJson(ledger).object();
    o.insert(QLatin1String(key), value);
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

/// The ledger on disk as a JSON object (empty: no file). Read by hand, so that a test compiles against a ledger that does not know a key yet.
QJsonObject ledgerJson(const QTemporaryDir& root) {
    return QJsonDocument::fromJson(update::test::readAll(root.filePath(QStringLiteral("data/update-state.json")))).object();
}
/// The ledger on disk holds an operator's request (row 56): written by hand, as above.
void requestOnDisk(const QTemporaryDir& root, const QString& version, const QString& hold) {
    QJsonObject o = ledgerJson(root);
    o.insert(QStringLiteral("requestVersion"), version);
    o.insert(QStringLiteral("requestHold"), hold);
    write(root.filePath(QStringLiteral("data/update-state.json")), QJsonDocument(o).toJson(QJsonDocument::Indented));
}
/// The ledger on disk says that no request stands: the key is there (1.0.4 writes it) and empty.
bool noRequestOnDisk(const QTemporaryDir& root) {
    const QJsonObject o = ledgerJson(root);
    return o.contains(QStringLiteral("requestVersion")) && o.value(QStringLiteral("requestVersion")).toString().isEmpty();
}

/// What 1.0.2's parseLedger makes of a file (app/integration/update_ledger.cpp at the tag v1.0.2, transcribed: eight keys and "format"; nothing else is looked
/// at, so a key it does not know is no reason to refuse). A rolled-back wall reads the ledger of the new version with this.
struct Ledger102 {
    QString version;
    int buildsCut = 0, discards = 0, badDownloads = 0;
    bool fullOnly = false;
    std::int64_t lastArmNight = -1, stagedAtMs = -1;
};
std::optional<Ledger102> read102(const QByteArray& bytes) {
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &e);
    if (e.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("format")).toInt() != 1) return std::nullopt;
    const auto count = [&](const char* key) { return std::clamp(o.value(QLatin1String(key)).toInt(), 0, 1000); };
    Ledger102 l;
    l.version = o.value(QStringLiteral("version")).toString().left(32);
    l.buildsCut = count("buildsCut");
    l.discards = count("discards");
    l.badDownloads = count("badDownloads");
    l.fullOnly = o.value(QStringLiteral("fullOnly")).toBool();
    l.lastArmNight = static_cast<std::int64_t>(o.value(QStringLiteral("lastArmNight")).toDouble(-1));
    l.stagedAtMs = static_cast<std::int64_t>(o.value(QStringLiteral("stagedAtMs")).toDouble(-1));
    return l;
}

}  // namespace

class TestIntUpdate : public QObject {
    Q_OBJECT
private slots:
    /// CR-1d (required): three packages of one version thrown away in a row, and the app stops staging it by itself; the operator lifts it.
    void threeDiscardsInARowStopTheVersion() {
        QTemporaryDir root;
        for (int n = 1; n <= 3; ++n) {
            Start s(root);
            s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", n));
            s.make().start();
            s.settle();
            QVERIFY(!QFile::exists(s.updateDir() + QStringLiteral("/last-result.txt")));   // read once, and the decision kept
            QCOMPARE(s.c->ledger().discards, n);
            QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
            const bool stop = n >= update::kMaxDiscards;
            QCOMPARE(s.c->status().errorCode == kErrUpdateNeedsAttention, stop);
            QCOMPARE(s.c->ledger().stopStaging(), stop);
        }
        Start s(root);
        s.make().start();
        s.settle();
        QVERIFY(s.c->ledger().stopStaging());   // across a restart without a new result
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);   // and the panel still says so (CR-2 B1)
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
        s.c->checkNow();
        QVERIFY(!s.c->ledger().stopStaging());
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
    }
    void anotherVersionStartsTheCountAgain() {
        QTemporaryDir root;
        { Start s(root); s.lastResult(result("rejected", "2.0.0", "build.io", 3)); s.make().start(); QVERIFY(s.c->ledger().stopStaging()); }
        Start s(root);
        s.lastResult(result("rejected", "2.0.1", "staging.incomplete", 1));
        s.make().start();
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.1"));
        QCOMPARE(s.c->ledger().discards, 1);
        QVERIFY(!s.c->ledger().needsAttention());
    }
    void aRejectionWithoutACountChangesNothing() {
        QTemporaryDir root;
        Start s(root);
        s.lastResult(result("rejected", "2.0.0", "staging.same_version"));
        s.make().start();
        QCOMPARE(s.c->ledger().discards, 0);
        QVERIFY(!s.c->ledger().needsAttention());
    }
    void aMalformedStagingCountsForTheVersionThatWasStaged() {
        QTemporaryDir root;
        { Start s(root); s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", 1)); s.make().start(); }
        Start s(root);
        s.lastResult(result("rejected", "unknown", "staging.malformed", 2));
        s.make().start();
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->ledger().discards, 2);
    }

    /// Ruling 65/89: three builds cut in a row: still staged, but no longer armed by itself; the operator's "install now" still arms it.
    void threeCutBuildsStopTheArming() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3));
        s.make().start();
        QVERIFY(s.c->ledger().stopArming());
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(s.armed());
    }
    /// CR-2 B1: the needs-attention notice survives a restart without a new last-result, and the tick neither arms nor clears it.
    void theNoticeSurvivesARestart() {
        QTemporaryDir root;
        { Start s(root); s.stage("2.0.0"); s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3)); s.make().start(); s.settle();
          QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention)); }
        Start s(root);
        s.make().start();
        s.settle();
        QVERIFY(s.c->ledger().stopArming());
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        s.c->tick();
        QVERIFY(s.exits.empty() && !s.armed());
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
    }
    /// CR-2 B1: with a feed URL and an offline PC the start-up check does not overwrite the notice.
    void theNoticeSurvivesAnOfflineCheck() {
        struct Down final : update::HttpClient {
            common::Result<void> get(const update::HttpGet&, update::HttpSink&) override { return common::Error{update::errors::kTransport, "offline"}; }
        };
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3));
        UpdateDeps d;
        d.updateDir = s.updateDir();
        d.appDir = root.filePath(QStringLiteral("app"));
        d.stateFile = root.filePath(QStringLiteral("data/update-state.json"));
        d.downloadDir = root.filePath(QStringLiteral("update/downloads"));
        d.installed = Version{1, 0, 0};
        d.files = &s.files;
        d.osClock = &s.clock;
        d.autoEnabled = [] { return true; };
        d.feedUrl = QStringLiteral("https://example.invalid/feed.json");
        d.http = [] { return std::unique_ptr<update::HttpClient>(new Down()); };
        d.activity = &s.idle;
        d.mayExit = [] { return true; };
        d.exit = [](int) {};
        d.runAsync = [](std::function<void()> work) { work(); };
        QDir().mkpath(root.filePath(QStringLiteral("data")));
        UpdateController c(std::move(d));
        c.start();
        s.settle();
        QVERIFY(c.ledger().stopArming());
        QCOMPARE(c.status().phase, settings::UpdateStatus::Phase::Failed);
        QCOMPARE(c.status().errorCode, std::string(kErrUpdateNeedsAttention));
    }
    void twoCutBuildsArmAgain() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 2));
        s.make().start();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    void aBaseMismatchAsksForTheFullPackage() {
        QTemporaryDir root;
        Start s(root);
        s.lastResult(result("base-mismatch", "2.0.0", "staging.base_mismatch"));
        s.make().start();
        QVERIFY(s.c->ledger().fullOnly);
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->ledger().discards, 0);   // not a bad version, not a discard
    }
    void aConfirmedVersionClearsEverything() {
        QTemporaryDir root;
        { Start s(root); s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3)); s.make().start(); }
        Start s(root);
        s.lastResult(result("confirmed", "2.0.0", "-"));
        s.make().start();
        QVERIFY(!s.c->ledger().needsAttention());
        QVERIFY(s.c->ledger().version.isEmpty());
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::UpToDate);
    }

    /// Decision 2: only a quiet moment arms, once per night, and only with a launcher to apply it.
    void armsOnlyWhenQuiet() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.make().start();
        s.hour = 14;   // outside the window, staged just now: no grace yet
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.hour = 2;
        s.idle.slideshow = true;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.idle.slideshow = false;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(s.armed());
    }
    /// A launcher that does not apply (no space, an old marker) brings the app back: the same night is not armed again, so N starts are not N
    /// dark minutes.
    void oneArmingPerNight() {
        QTemporaryDir root;
        { Start s(root); s.stage("2.0.0"); s.make().start(); s.c->tick(); QCOMPARE(s.exits.size(), size_t(1)); }
        QFile::remove(root.filePath(QStringLiteral("update/armed")));   // the launcher deleted the marker and started the app again
        for (int n = 0; n < 5; ++n) {
            Start s(root);
            s.make().start();
            s.c->tick();
            QVERIFY(s.exits.empty());
            QVERIFY(!s.armed());
        }
    }
    void noExitWithoutALauncher() {
        QTemporaryDir root;
        Start s(root);
        s.launcher = false;
        s.stage("2.0.0");
        s.make().start();
        s.c->tick();
        s.c->installNow();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
    }
    void updateAutoOffWaitsForTheOperator() {
        QTemporaryDir root;
        Start s(root);
        s.autoOn = false;
        s.stage("2.0.0");
        s.make().start();
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    void installNowWaitsForAQuietMomentToo() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.make().start();
        s.idle.slideshow = true;
        s.c->installNow();
        QVERIFY(s.exits.empty());
        s.idle.slideshow = false;
        s.hour = 15;   // the operator asked: no window needed, only no slideshow and no prayer
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    /// Ruling 231b: the prayer window of the USB text is the one the arming waits by (quiet_time.h rule 2), both bounds included, to the
    /// millisecond; no prayer times: never inside (that rule is skipped then).
    void thePrayerWindowOfTheUsbText() {
        constexpr std::int64_t P = 1797240000000LL;
        update::QuietInputs in;
        in.prayers = {common::UtcMs{P - 6LL * 3600 * 1000}, common::UtcMs{P}};
        auto at = [&](std::int64_t ms) {
            in.now = common::UtcMs{ms};
            return insidePrayerWindow(in);
        };
        QVERIFY(!at(P - update::kBeforePrayerMs - 1));
        QVERIFY(at(P - update::kBeforePrayerMs));
        QVERIFY(at(P));
        QVERIFY(at(P + update::kAfterPrayerMs));
        QVERIFY(!at(P + update::kAfterPrayerMs + 1));
        in.prayers.clear();
        QVERIFY(!at(P));
        // the controller reads the same through its time source, and the arming agrees with it
        QTemporaryDir root;
        Start s(root);
        s.clock.setUtc(common::UtcMs{P + update::kAfterPrayerMs});
        s.prayers = {common::UtcMs{P}};
        s.stage("2.0.0");
        s.make().start();
        QVERIFY(s.c->insidePrayerWindowNow());
        s.c->installNow();
        QVERIFY(s.exits.empty());   // waits until after the prayer, as the text says
        s.clock.setUtc(common::UtcMs{P + update::kAfterPrayerMs + 1});
        QVERIFY(!s.c->insidePrayerWindowNow());
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});   // and goes the first minute after it
        s.prayers.clear();
        QVERIFY(!s.c->insidePrayerWindowNow());
    }
    /// Ruling 231c: why a staged update waits is in the log, one line per version, trigger and reason (not one a minute), and the arming
    /// line follows when it goes.
    void waitDecisionsAreLogged() {
        QTemporaryDir root, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        auto lines = [&] {
            QFile f(logs.filePath(QStringLiteral("mithnah.log")));
            QStringList out;
            if (f.open(QIODevice::ReadOnly))
                for (const QByteArray& l : f.readAll().split('\n'))
                    if (l.contains("waiting") || l.contains("armed")) out << QString::fromUtf8(l);
            return out;
        };
        s.hour = 14;   // outside 02:00-03:30, staged just now
        for (int i = 0; i < 5; ++i) s.c->tick();
        QCOMPARE(lines().size(), 1);
        QVERIFY2(lines().at(0).contains(QStringLiteral("WARN")) && lines().at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")), qPrintable(lines().join('\n')));
        s.idle.slideshow = true;
        for (int i = 0; i < 3; ++i) s.c->tick();
        s.idle.slideshow = false;
        s.c->tick();
        QCOMPARE(lines().size(), 3);
        QVERIFY(lines().at(1).contains(QStringLiteral("waiting 2.0.0 (scheduled): slideshow_open")));
        QVERIFY(lines().at(2).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")));
        // the operator asks near a prayer: the trigger and the reason change
        s.prayers = {common::UtcMs{s.clock.nowUtc().ms + 5 * 60 * 1000}};
        s.c->installNow();
        s.c->tick();
        QCOMPARE(lines().size(), 4);
        QVERIFY(lines().at(3).contains(QStringLiteral("waiting 2.0.0 (operator): near_prayer")));
        s.prayers.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QCOMPARE(lines().size(), 5);
        QVERIFY(lines().at(4).contains(QStringLiteral("armed 2.0.0 (operator)")));
        s.c.reset();   // before the logger it writes to
    }
    /// Ruling 448: the line tools/ci/rehearsal.py parses ("armed <version> (<reason>): exit 75") is what the app writes, byte for byte. The text is
    /// built from launcher::kExitApplyUpdate now; this test is what guards that change from a typed literal, with the rehearsal's own regex.
    void armedLineMatchesTheRehearsal() {
        QTemporaryDir root, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        s.c->tick();   // 02:30, inside the window, no prayer known: armed by the scheduled rule
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        s.c.reset();   // before the logger it writes to
        const QStringList armed = logLines(logs.path(), "armed ");
        QCOMPARE(armed.size(), 1);
        QVERIFY2(armed.at(0).contains(QStringLiteral(" WARN ")), qPrintable(armed.at(0)));   // the app log keeps warnings and above only
        QVERIFY2(armed.at(0).endsWith(QStringLiteral(" armed 2.0.0 (window): exit 75")), qPrintable(armed.at(0)));   // the literal text, pinned
        // the regex the rehearsal uses, read from its source: ARMED_LINE = re.compile(r"armed (\S+) \((\w+)\): exit %d" % EXIT_APPLY_UPDATE)
        QFile py(QStringLiteral(MITHNAH_SOURCE_DIR "/tools/ci/rehearsal.py"));
        QVERIFY2(py.open(QIODevice::ReadOnly), "tools/ci/rehearsal.py is not readable");
        const QRegularExpressionMatch def = QRegularExpression(QStringLiteral("^ARMED_LINE = re\\.compile\\(r\"(.*)\" % EXIT_APPLY_UPDATE\\)$"),
                                                               QRegularExpression::MultilineOption).match(QString::fromUtf8(py.readAll()));
        QVERIFY2(def.hasMatch(), "ARMED_LINE is not defined in tools/ci/rehearsal.py as this test expects");
        QString pattern = def.captured(1);
        pattern.replace(QStringLiteral("%d"), QString::number(mithnah::launcher::kExitApplyUpdate));
        const QRegularExpressionMatch hit = QRegularExpression(pattern).match(armed.at(0));
        QVERIFY2(hit.hasMatch(), qPrintable(pattern + QLatin1String(" does not match ") + armed.at(0)));
        QCOMPARE(hit.captured(1), QStringLiteral("2.0.0"));
        QCOMPARE(hit.captured(2), QStringLiteral("window"));
    }
    /// Ruling 432: a tick held at the screen gate says what holds the screen, once per change; the missing launcher is not the screen and
    /// writes nothing.
    void theScreenGateIsLogged() {
        QTemporaryDir root, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        s.holder = QStringLiteral("settings");
        for (int i = 0; i < 3; ++i) s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 1);
        QVERIFY(logLines(logs.path(), "waiting").at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): screen_in_use settings")));
        s.holder = QStringLiteral("usb_question");
        s.c->tick();
        s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 2);
        QVERIFY(logLines(logs.path(), "waiting").at(1).contains(QStringLiteral("screen_in_use usb_question")));
        s.holder.clear();
        s.launcher = false;
        s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 2);
        QVERIFY(s.exits.empty());
        s.launcher = true;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        s.c.reset();
    }
    /// Ruling 432 on the scheduled path: "already armed tonight" once per night (not per tick), "auto-update off" once per start.
    void alreadyArmedAndAutoOffAreLoggedOnce() {
        QTemporaryDir root, logs;
        log::LoggerOptions lo;
        lo.directory = logs.path();
        { Start s(root); s.stage("2.0.0"); s.make().start(); s.c->tick(); QCOMPARE(s.exits.size(), size_t(1)); }
        QFile::remove(root.filePath(QStringLiteral("update/armed")));   // the launcher did not apply it and started the app again
        {
            Start s(root);
            log::Logger logger(s.clock, lo);
            QVERIFY(logger.open().ok());
            s.logger = &logger;
            s.make().start();
            for (int i = 0; i < 4; ++i) s.c->tick();
            QVERIFY(s.exits.empty());
            QCOMPARE(logLines(logs.path(), "waiting").size(), 1);
            QVERIFY(logLines(logs.path(), "waiting").at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): already armed tonight")));
            s.c.reset();
        }
        QTemporaryDir root2, logs2;
        lo.directory = logs2.path();
        Start s(root2);
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.autoOn = false;
        s.stage("2.0.0");
        s.make().start();
        for (int i = 0; i < 4; ++i) s.c->tick();
        QCOMPARE(logLines(logs2.path(), "waiting").size(), 1);
        QVERIFY(logLines(logs2.path(), "waiting").at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): auto-update off")));
        s.c->installNow();   // the operator still can
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QCOMPARE(logLines(logs2.path(), "auto-update off").size(), 1);
        s.c.reset();
    }
    /// Ruling 433: the previous-line rule holds, but a package discarded and staged again (the same version) logs its wait again.
    void aRestagedPackageLogsItsWaitAgain() {
        QTemporaryDir root, logs, usb;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        s.hour = 14;
        s.c->tick();
        s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 1);
        const QString missing = usb.filePath(QStringLiteral("gone.mup"));   // a stick taken out: the stage fails and the staged state is read again
        QVERIFY(QDir(s.updateDir() + QStringLiteral("/staging")).removeRecursively());   // the launcher threw the staged package away
        s.c->stageFromUsb(missing, QStringLiteral("2.0.0"));
        s.settle();
        QVERIFY(!s.c->staged());
        s.stage("2.0.0");   // staged again, the same version
        s.c->stageFromUsb(missing, QStringLiteral("2.0.0"));
        s.settle();
        QVERIFY(s.c->staged());
        s.c->tick();
        const QStringList lines = logLines(logs.path(), "waiting");
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")));
        QVERIFY(lines.at(1).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")));
        s.c.reset();
    }
    /// Decision 4: exit 76 after 7 days, in the window, once per night; never without a launcher.
    void theWeeklyRestart() {
        QTemporaryDir root;
        Start s(root);
        s.make().start();
        s.uptime = UpdateController::kWeeklyRestartMs - 60000;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.uptime = UpdateController::kWeeklyRestartMs;
        s.hour = 14;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.launcher = false;
        s.hour = 2;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.launcher = true;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitRestart});
        QVERIFY(!s.armed());
    }

    /// A package that fails its own manifest is not the version's fault: counted by the app, three in a row stop it.
    void packagesThatFailTheirManifestAreCounted() {
        QTemporaryDir root, usb;
        const QString bad = usb.filePath(QStringLiteral("mithnah-2.0.0.mup"));
        write(bad, "not a zip at all");
        for (int n = 1; n <= kMaxBadDownloads; ++n) {
            Start s(root);
            s.make().start();
            s.c->stageFromUsb(bad, QStringLiteral("2.0.0"));
            s.settle();
            QCOMPARE(s.c->ledger().badDownloads, n);
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
            QCOMPARE(s.c->status().errorCode == kErrUpdateNeedsAttention, n >= kMaxBadDownloads);
            QVERIFY(QFile::exists(bad));   // never written to a USB stick
        }
        QVERIFY(!QDir(root.filePath(QStringLiteral("update/staging"))).exists());
    }

    // ---- Guards: what the controller does today with each outcome, pinned before its staging is reworked (ruling 620). All are meant to pass
    // on the controller they were written against; each comment names the change that would turn it red. ----

    /// A stopped version stays stopped, and stays that version, when a stick brings a refused package or is pulled out; a good package lifts
    /// the stop, whether it is the stopped version or another. Red if a refusal lifted the stop or wrote its own version into the ledger.
    void onlyAGoodUsbPackageLiftsTheStop_data() {
        QTest::addColumn<QString>("good");
        QTest::newRow("the stopped version again") << QStringLiteral("2.0.0");
        QTest::newRow("another version") << QStringLiteral("3.0.0");
    }
    void onlyAGoodUsbPackageLiftsTheStop() {
        QFETCH(QString, good);
        QTemporaryDir root, usb;
        Start s(root);
        s.trusted = update::test::trustA();
        s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", update::kMaxDiscards));
        s.make().start();
        s.settle();
        QVERIFY(s.c->ledger().stopStaging());
        UpdateLedger expected = s.c->ledger();
        s.c->stageFromUsb(package(usb, QStringLiteral("foreign.mup"), QStringLiteral("3.0.0"), QString(), update::test::testSeed("test-key-b")),
                          QStringLiteral("3.0.0"));
        s.settle();
        expected.badDownloads = 1;   // the refused package counts; nothing else changes
        QVERIFY(s.c->ledger() == expected);
        s.c->stageFromUsb(usb.filePath(QStringLiteral("pulled-out.mup")), QStringLiteral("3.0.0"));
        s.settle();
        QVERIFY(s.c->ledger() == expected);
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
        QVERIFY(!s.c->staged());

        s.c->stageFromUsb(package(usb, QStringLiteral("good.mup"), good), good);
        s.settle();
        QCOMPARE(s.c->ledger().version, good);
        QVERIFY(!s.c->ledger().needsAttention());
        QCOMPARE(s.c->ledger().discards + s.c->ledger().badDownloads, 0);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->status().version, good);
        QCOMPARE(s.c->status().errorCode, std::string());
    }
    /// A delta that does not fit this PC: "full only" for that version, one more look at the feed, and the full package is prepared.
    /// Red if the second look went, or asked for the delta again.
    void aDeltaThatDoesNotFitFetchesTheFullPackage() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")),
              package(web, QStringLiteral("delta.mup"), QStringLiteral("2.0.0"), QStringLiteral("1.0.0")));
        Start s(root);
        connectTo(s, site);
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 2);
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/delta.mup")), 1);
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 1);
        QCOMPARE(site.asked.last(), QStringLiteral("https://example.invalid/full.mup"));
        QVERIFY(s.c->ledger().fullOnly);
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->ledger().badDownloads, 0);   // not a bad package
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
    }
    /// A feed whose "full" package does not fit either: the second look is the last one, and "check now" looks once, not twice.
    /// Red (it asks until the site stops answering) if the one retry were not counted for the whole run.
    void aWrongBaseNeverLoops() {
        QTemporaryDir root, web;
        Site site;
        const QString misfit = package(web, QStringLiteral("delta.mup"), QStringLiteral("2.0.0"), QStringLiteral("1.0.0"));
        offer(site, QStringLiteral("2.0.0"), misfit, misfit);
        Start s(root);
        connectTo(s, site);
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 2);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        QCOMPARE(s.c->status().errorCode, std::string(update::errors::kWrongBase));
        QVERIFY(s.c->ledger().fullOnly);
        QVERIFY(!s.c->staged());
        s.c->checkNow();
        s.settle();
        QCOMPARE(site.checks(), 3);
    }
    /// The same from a stick: "full only", one look at the feed, the version of the ledger unchanged; a second such stick does not look again.
    /// Red if the stick's refusal stopped setting "full only", stopped looking online, or looked for every stick.
    void aWrongBaseFromUsbLooksOnlineOnce() {
        QTemporaryDir root, usb;
        Site site;   // serves nothing: offline
        Start s(root);
        connectTo(s, site);
        s.autoOn = false;   // no check at the start
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 0);
        const QString stick = package(usb, QStringLiteral("delta.mup"), QStringLiteral("2.0.0"), QStringLiteral("0.9.0"));
        for (int n = 0; n < 2; ++n) {
            s.c->stageFromUsb(stick, QStringLiteral("2.0.0"));
            s.settle();
            QCOMPARE(site.checks(), 1);
            QVERIFY(s.c->ledger().fullOnly);
            QCOMPARE(s.c->ledger().version, QString());
            QCOMPARE(s.c->ledger().badDownloads, 0);
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        }
    }
    /// At 14:30 an update that the app fetched by itself waits for the night; one from a stick, after «نعم», goes at the next minute.
    /// Red if the automatic check passed for the operator's request, or the stick did not.
    void onlyAUsbPackageIsTheOperatorsRequest() {
        QTemporaryDir web;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"));
        {
            QTemporaryDir root;
            Site site;
            offer(site, QStringLiteral("2.0.0"), full);
            Start s(root);
            connectTo(s, site);
            s.hour = 14;
            s.make().start();
            s.settle();
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
            s.c->tick();
            QVERIFY(s.exits.empty());
            QVERIFY(!s.armed());
            s.hour = 2;
            s.c->tick();
            QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        }
        QTemporaryDir root;
        Start s(root);
        s.trusted = update::test::trustA();
        s.hour = 14;
        s.make().start();
        s.c->stageFromUsb(full, QStringLiteral("2.0.0"));
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(s.armed());
    }
    /// An offline PC with a prepared update and nothing stopped: still "ready", with its version and no error, after the check at the start
    /// and after "check now". Red if a failed check showed its own error over it.
    void aFailedCheckKeepsAPreparedUpdateReady() {
        QTemporaryDir root;
        Site site;   // serves nothing: offline
        Start s(root);
        connectTo(s, site);
        s.stage("2.0.0");
        s.make().start();
        s.settle();
        for (int checks = 1; checks <= 2; ++checks) {
            QCOMPARE(site.checks(), checks);
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
            QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
            QCOMPARE(s.c->status().errorCode, std::string());
            QVERIFY(!s.c->ledger().needsAttention());
            s.c->checkNow();
            s.settle();
        }
    }
    /// The copy kept for staging again (downloads/staged.mup) and the prepared update are those of the last package that passed, whatever was
    /// refused after it. Red if the copy were made, or the old one removed, before the staging has succeeded.
    void theKeptCopyFollowsOnlyASuccessfulStaging() {
        QTemporaryDir root, usb;
        Start s(root);
        s.trusted = update::test::trustA();
        s.make().start();
        const QString kept = root.filePath(QStringLiteral("update/downloads/staged.mup"));
        const QString descriptor = s.updateDir() + QStringLiteral("/staging/staging.txt");
        const QString second = package(usb, QStringLiteral("second.mup"), QStringLiteral("2.0.0"));
        s.c->stageFromUsb(second, QStringLiteral("2.0.0"));
        s.settle();
        const QByteArray keptBytes = update::test::readAll(kept);
        const QByteArray prepared = update::test::readAll(descriptor);
        QVERIFY(!keptBytes.isEmpty());
        QCOMPARE(keptBytes, update::test::readAll(second));
        QVERIFY(prepared.contains("version 2.0.0\n"));
        const QStringList refused{
            package(usb, QStringLiteral("foreign.mup"), QStringLiteral("3.0.0"), QString(), update::test::testSeed("test-key-b")),
            package(usb, QStringLiteral("misfit.mup"), QStringLiteral("3.0.0"), QStringLiteral("0.9.0")),
            usb.filePath(QStringLiteral("pulled-out.mup")),
        };
        for (const QString& path : refused) {
            s.c->stageFromUsb(path, QStringLiteral("3.0.0"));
            s.settle();
            QVERIFY2(update::test::readAll(kept) == keptBytes, qPrintable(path));
            QVERIFY2(update::test::readAll(descriptor) == prepared, qPrintable(path));
            QVERIFY2(s.c->staged(), qPrintable(path));
        }
        const QString third = package(usb, QStringLiteral("third.mup"), QStringLiteral("3.0.0"));
        s.c->stageFromUsb(third, QStringLiteral("3.0.0"));
        s.settle();
        QCOMPARE(update::test::readAll(kept), update::test::readAll(third));
        QVERIFY(update::test::readAll(descriptor).contains("version 3.0.0\n"));
    }

    // ---- Ruling 626: the 48 hour grace counts on the wall's time, and only from a stamp that can be true ----

    /// A dead clock battery (Windows in 2010) under a time confirmed from the phone: an update fetched at 14:30 waits for the night; 49 hours
    /// later by the wall's time it goes at the first quiet moment. The marker for the launcher keeps Windows' own time.
    /// Before the change: the stamp is of 2010, the grace is "over" at once, and the first tick exits with 75.
    void aDeadClockIsNotTwoDaysOfWaiting() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        const common::UtcMs windows{1262304000000LL};   // 2010-01-01
        const common::UtcMs staged{1797200000000LL};
        s.clock.setUtc(windows);
        s.wall = staged;
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        s.c->tick();
        QVERIFY(s.exits.empty());
        QCOMPARE(s.c->ledger().stagedAtMs, staged.ms);
        s.wall = common::UtcMs{staged.ms + 47 * kHour};
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.wall = common::UtcMs{staged.ms + 49 * kHour};
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(update::test::readAll(s.updateDir() + QStringLiteral("/armed")).contains("utc_ms " + QByteArray::number(static_cast<qlonglong>(windows.ms)) + "\n"));
    }
    /// The stamp found in the ledger at a start, at 14:30: one that cannot be true gives no grace, so the update waits for the night, and
    /// then goes. No migration: it holds for a ledger of 1.0.2, which has Windows' own clock in it.
    /// Before the change: "before the build" exits with 75 at 14:30. The other rows are guards.
    void aStampThatCannotBeTrueGivesNoGrace_data() {
        QTest::addColumn<qint64>("stamp");
        QTest::addColumn<bool>("grace");
        const qint64 now = 1797200000000LL;
        QTest::newRow("49 hours ago") << qint64(now - 49 * kHour) << true;
        QTest::newRow("the build itself") << qint64(kBuild.ms) << true;
        QTest::newRow("just before the build") << qint64(kBuild.ms - 1) << false;
        QTest::newRow("Windows of 2010") << qint64(1262304000000LL) << false;
        QTest::newRow("in the future") << qint64(now + 1) << false;
        QTest::newRow("unknown") << qint64(-1) << false;
    }
    void aStampThatCannotBeTrueGivesNoGrace() {
        QFETCH(qint64, stamp);
        QFETCH(bool, grace);
        QTemporaryDir root;
        Start s(root);
        s.clock.setUtc(common::UtcMs{1797200000000LL});
        s.stage("2.0.0");
        UpdateLedger old;
        old.version = QStringLiteral("2.0.0");
        old.stagedAtMs = stamp;
        ledger103OnDisk(root, old);   // the form of 1.0.3 and older (no key for the stamp's version): the stamp is 2.0.0's, the version staged (ruling 857)
        s.make().start();
        QCOMPARE(s.c->ledger().stagedAtMs, std::int64_t(stamp));
        s.hour = 14;
        s.c->tick();
        QCOMPARE(s.exits.empty(), !grace);
        s.hour = 2;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Staged while the time was in Doubt or Unset: no stamp, also when the time is put right afterwards; only the night window.
    /// Before the change: the stamp is written, and 49 hours later the update goes at 14:30.
    void anUntrustedTimeLeavesNoStamp() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        s.timeTrusted = false;
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->ledger().stagedAtMs, std::int64_t(-1));
        s.timeTrusted = true;
        s.clock.advanceMs(49 * kHour);
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.hour = 2;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 642: neither end may be in Doubt. Windows runs 49 hours ahead under a confirmed correction; the update is staged on the right
    /// time, then the correction is lost (Doubt) and the wall shows Windows' time: an hour after the staging the 48 hours look over. It waits
    /// for the night window, which holds in Doubt as before. With the time confirmed again, the hours that have really passed count.
    /// Before the change: the first tick in Doubt exits with 75 at 14:30.
    void aLostCorrectionDoesNotEndTheGraceEarly_data() {
        QTest::addColumn<bool>("confirmedAgain");
        QTest::newRow("still in doubt at night") << false;
        QTest::newRow("confirmed again") << true;
    }
    void aLostCorrectionDoesNotEndTheGraceEarly() {
        QFETCH(bool, confirmedAgain);
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        const common::UtcMs staged{1797200000000LL};
        s.clock.setUtc(common::UtcMs{staged.ms + 49 * kHour});
        s.wall = staged;
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->ledger().stagedAtMs, staged.ms);
        s.wall.reset();   // the correction is lost
        s.timeTrusted = false;
        s.clock.advanceMs(kHour);
        s.c->tick();
        QVERIFY(s.exits.empty());
        QCOMPARE(s.c->ledger().stagedAtMs, staged.ms);   // the stamp itself stays
        if (confirmedAgain) {
            s.timeTrusted = true;
            s.wall = common::UtcMs{staged.ms + 2 * kHour};
            s.c->tick();
            QVERIFY(s.exits.empty());
            s.wall = common::UtcMs{staged.ms + 48 * kHour};
        } else {
            s.hour = 2;
        }
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    // ---- Ruling 659: the same version staged again is the same wait ----

    /// A wall with internet that is switched off every night, so it never sees 02:00: the feed offers the waiting version at every start. The
    /// stamp stays that of the first staging, and 49 hours after it the update goes at 14:30. A start in Doubt does not spoil the stamp.
    /// Before the change: every start writes a new stamp (in Doubt: none), and the update never goes by itself.
    void aVersionStagedAgainKeepsItsStamp_data() {
        QTest::addColumn<bool>("doubtAtTheLastStart");
        QTest::newRow("the time is good at every start") << false;
        QTest::newRow("the last start is in doubt") << true;
    }
    void aVersionStagedAgainKeepsItsStamp() {
        QFETCH(bool, doubtAtTheLastStart);
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        const common::UtcMs first{1797200000000LL};
        int starts = 0;
        for (const std::int64_t hours : {0, 24, 49}) {
            const bool last = hours == 49;
            Start s(root);
            connectTo(s, site);
            s.clock.setUtc(common::UtcMs{first.ms + hours * kHour});
            s.timeTrusted = !(last && doubtAtTheLastStart);
            s.hour = 14;
            s.make().start();
            s.settle();
            QCOMPARE(site.checks(), ++starts);   // the feed answered, and the package was staged again
            QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 1);   // from the one download (ruling 669)
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
            QCOMPARE(s.c->ledger().stagedAtMs, first.ms);
            s.c->tick();
            if (!last) {
                QVERIFY(s.exits.empty());
                continue;
            }
            if (doubtAtTheLastStart) {
                QVERIFY(s.exits.empty());   // ruling 642
                s.timeTrusted = true;       // confirmed
                s.c->tick();
            }
            QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        }
    }
    /// Another version is another wait, also when the ledger already named it (a bad download of it was counted while the older one waited).
    /// A guard: red if the stamp were kept for a version that was not the one waiting.
    void anotherVersionGetsItsOwnStamp_data() {
        QTest::addColumn<QString>("ledgerVersion");
        QTest::newRow("the ledger is about the waiting version") << QStringLiteral("2.0.0");
        QTest::newRow("the ledger is about the new one") << QStringLiteral("3.0.0");
    }
    void anotherVersionGetsItsOwnStamp() {
        QFETCH(QString, ledgerVersion);
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("3.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("3.0.0")));
        Start s(root);
        connectTo(s, site);
        const common::UtcMs now = s.clock.nowUtc();
        s.stage("2.0.0");
        UpdateLedger ledger;
        ledger.version = ledgerVersion;
        ledger.badDownloads = 1;
        ledger.stagedAtMs = now.ms - 49 * kHour;
        write(root.filePath(QStringLiteral("data/update-state.json")), renderLedger(ledger));
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        QCOMPARE(s.c->ledger().version, QStringLiteral("3.0.0"));
        QCOMPARE(s.c->ledger().stagedAtMs, now.ms);
        s.c->tick();
        QVERIFY(s.exits.empty());
    }
    /// What the ledger holds for the waiting version when it is staged again: a stamp that cannot be true gives way to a good one, but not to
    /// none; the counts stay, and with them the stop. Before the change the Doubt row loses the stamp; the others are guards.
    void stagedAgainTheLedgerOnlyGetsBetter_data() {
        QTest::addColumn<qint64>("stamp");
        QTest::addColumn<bool>("trusted");
        QTest::addColumn<qint64>("expected");
        QTest::addColumn<bool>("form103");   // the ledger as 1.0.3 wrote it (no key for the stamp's version), or as 1.0.4 writes it (the stamp names 2.0.0)
        const qint64 now = 1797200000000LL, windows2010 = 1262304000000LL;
        for (const bool form103 : {false, true}) {
            const char* form = form103 ? ", 1.0.3 ledger" : ", 1.0.4 ledger";
            QTest::newRow(qPrintable(QStringLiteral("Windows of 2010, a good time now") + form)) << windows2010 << true << now << form103;
            QTest::newRow(qPrintable(QStringLiteral("in the future, a good time now") + form)) << qint64(now + kHour) << true << now << form103;
            QTest::newRow(qPrintable(QStringLiteral("unknown, a good time now") + form)) << qint64(-1) << true << now << form103;
            QTest::newRow(qPrintable(QStringLiteral("a good stamp, in doubt now") + form)) << qint64(now - kHour) << false << qint64(now - kHour) << form103;
            QTest::newRow(qPrintable(QStringLiteral("unknown, in doubt now") + form)) << qint64(-1) << false << qint64(-1) << form103;
        }
    }
    void stagedAgainTheLedgerOnlyGetsBetter() {
        QFETCH(qint64, stamp);
        QFETCH(bool, trusted);
        QFETCH(qint64, expected);
        QFETCH(bool, form103);
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        s.clock.setUtc(common::UtcMs{1797200000000LL});
        s.timeTrusted = trusted;
        s.stage("2.0.0");
        UpdateLedger ledger;
        ledger.version = QStringLiteral("2.0.0");
        ledger.buildsCut = update::kMaxInterruptedBuilds;
        ledger.discards = 1;
        ledger.badDownloads = 1;
        ledger.fullOnly = true;
        ledger.lastVersion = QStringLiteral("1.0.0");   // the version that runs: nothing to announce
        ledger.stagedAtMs = stamp;
        ledger.stagedVersion = stamp >= 0 ? QStringLiteral("2.0.0") : QString();   // 1.0.4: the stamp names the version staged; 1.0.3: taken out below
        write(root.filePath(QStringLiteral("data/update-state.json")), form103 ? as103(ledger) : renderLedger(ledger));
        s.make().start();
        s.settle();
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 1);
        ledger.stagedAtMs = expected;
        ledger.stagedVersion = expected >= 0 ? QStringLiteral("2.0.0") : QString();   // ruling 672: a stamp names its version, and no stamp none
        QVERIFY(s.c->ledger() == ledger);
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
    }
    // ---- Rulings 672 and 689 (the 1.0.4 ledger item): a stamp names its version; a confirmation keeps the next version's stamp; a staged version the
    // launcher would refuse is not offered ----

    /// Ruling 672 (N1, RESIDUAL-RISKS "a device switched off at the moment of staging a newer version"): the newer version was renamed onto staging\ and
    /// the power went before the ledger was saved, so the ledger still holds the older version's stamp of 49 hours ago. That stamp is not the newer
    /// one's: at 14:30 nothing goes, at night it does. A 1.0.3 ledger (no key for the stamp's version) and a 1.0.4 one alike. The rows where the stamp is
    /// the staged version's own are guards.
    /// Before the change (d27ff87): the "power cut" rows exit with 75 at 14:30, by a grace that belongs to another version.
    void aStampBelongsToItsVersion_data() {
        QTest::addColumn<bool>("namedStamp");
        QTest::addColumn<QString>("onDisk");
        QTest::addColumn<bool>("grace");
        QTest::newRow("1.0.3 ledger, power cut after staging 2.1.0") << false << QStringLiteral("2.1.0") << false;
        QTest::newRow("1.0.4 ledger, power cut after staging 2.1.0") << true << QStringLiteral("2.1.0") << false;
        QTest::newRow("1.0.3 ledger, the stamp is 2.0.0's own") << false << QStringLiteral("2.0.0") << true;
        QTest::newRow("1.0.4 ledger, the stamp is 2.0.0's own") << true << QStringLiteral("2.0.0") << true;
    }
    void aStampBelongsToItsVersion() {
        QFETCH(bool, namedStamp);
        QFETCH(QString, onDisk);
        QFETCH(bool, grace);
        QTemporaryDir root;
        Start s(root);
        const common::UtcMs now = s.clock.nowUtc();
        s.stage(onDisk.toLatin1().constData());
        UpdateLedger old;
        old.version = QStringLiteral("2.0.0");
        old.lastVersion = QStringLiteral("1.0.0");
        old.stagedAtMs = now.ms - 49 * kHour;
        const QByteArray bytes = renderLedger(old);
        write(root.filePath(QStringLiteral("data/update-state.json")), namedStamp ? withKey(bytes, "stagedVersion", QStringLiteral("2.0.0")) : as103(old));
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().version, onDisk);
        s.c->tick();
        QCOMPARE(s.exits.empty(), !grace);
        if (grace) return;
        s.hour = 2;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    /// Ruling 689, line 2: the launcher writes "confirmed 1.0.0" after the app has looked for it, and in that first run 2.0.0 was staged (49 hours ago,
    /// one package of it thrown away since). At the next start the confirmation is about 1.0.0: 2.0.0's stamp and count stay, and at 14:30 it goes by
    /// its grace. The same for a rollback of 1.5.0 while 2.0.0 waits. A 1.0.3 ledger, the form the field has.
    /// Before the change (d27ff87): clearCounts wipes the stamp and the count; no exit at 14:30.
    void aConfirmationOfTheRunningVersionKeepsTheNextOnesStamp_data() {
        QTest::addColumn<QByteArray>("lastResult");
        QTest::addColumn<bool>("form103");
        QTest::newRow("confirmed 1.0.0, 1.0.3 ledger") << result("confirmed", "1.0.0", "-") << true;
        QTest::newRow("rolled back 1.5.0, 1.0.3 ledger") << result("rolled-back", "1.5.0", "trial.crash") << true;
        QTest::newRow("confirmed 1.0.0, 1.0.4 ledger") << result("confirmed", "1.0.0", "-") << false;
        QTest::newRow("rolled back 1.5.0, 1.0.4 ledger") << result("rolled-back", "1.5.0", "trial.crash") << false;
    }
    void aConfirmationOfTheRunningVersionKeepsTheNextOnesStamp() {
        QFETCH(QByteArray, lastResult);
        QFETCH(bool, form103);
        QTemporaryDir root;
        Start s(root);
        const common::UtcMs now = s.clock.nowUtc();
        s.stage("2.0.0");
        UpdateLedger ledger;
        ledger.version = QStringLiteral("2.0.0");
        ledger.discards = 1;
        ledger.lastVersion = QStringLiteral("1.0.0");
        ledger.stagedAtMs = now.ms - 49 * kHour;
        ledger.stagedVersion = QStringLiteral("2.0.0");   // the 1.0.4 form; the 1.0.3 form takes the key out
        if (form103) ledger103OnDisk(root, ledger);
        else ledgerOnDisk(root, ledger);
        s.lastResult(lastResult);
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->ledger().discards, 1);
        QCOMPARE(s.c->ledger().stagedAtMs, now.ms - 49 * kHour);
        QCOMPARE(s.c->ledger().stagedVersion, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    /// Ruling 689, line 3: a staged version that the launcher refuses (not newer than the installed one, or in bad-versions.txt) is not offered, not
    /// armed, and said once in the log. An installer that put 1.0.0 over a staged older update is one way to it.
    /// Before the change (d27ff87): the status is Ready with the install button, and the night tick exits with 75 for a refusal.
    void aStagedVersionTheLauncherWouldRefuseIsNotOffered_data() {
        QTest::addColumn<QString>("staged");
        QTest::addColumn<bool>("barred");
        QTest::addColumn<QString>("why");
        QTest::newRow("the installed version") << QStringLiteral("1.0.0") << false << QStringLiteral("not_newer");
        QTest::newRow("an older one") << QStringLiteral("0.9.0") << false << QStringLiteral("not_newer");
        QTest::newRow("a barred one") << QStringLiteral("2.0.0") << true << QStringLiteral("bad_version");
    }
    void aStagedVersionTheLauncherWouldRefuseIsNotOffered() {
        QFETCH(QString, staged);
        QFETCH(bool, barred);
        QFETCH(QString, why);
        QTemporaryDir root, logs;
        // the logger, and the clock it reads, outlive the controller that writes to it, on every exit path (a failed QVERIFY too)
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        s.stage(staged.toLatin1().constData());
        if (barred) write(s.updateDir() + QStringLiteral("/bad-versions.txt"), "mithnah-bad-versions 1\n" + staged.toLatin1() + "\n");
        s.make().start();
        s.settle();
        QVERIFY(!s.c->staged());
        QVERIFY(s.c->status().phase != settings::UpdateStatus::Phase::Ready);
        QVERIFY(s.c->status().version.isEmpty());
        s.c->installNow();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        const QStringList lines = logLines(logs.path(), "not offered");
        QCOMPARE(lines.size(), 1);
        QVERIFY2(lines.first().contains(staged + QStringLiteral(" not offered: ") + why), qPrintable(lines.first()));
    }

    /// Ruling 672: the stamp's version is written and read back; a 1.0.3 file (no key) says so, and a value that is not a version reads as none.
    void theStampsVersionIsKeptInTheLedger() {
        UpdateLedger l;
        l.version = QStringLiteral("2.0.0");
        l.stagedAtMs = 1797200000000LL;
        l.stagedVersion = QStringLiteral("2.0.0");
        const auto back = parseLedger(renderLedger(l));
        QVERIFY(back.has_value());
        QVERIFY(*back == l);
        QVERIFY(!back->stampVersionMissing);
        QJsonObject old = QJsonDocument::fromJson(renderLedger(l)).object();
        old.remove(QStringLiteral("stagedVersion"));
        const auto of103 = parseLedger(QJsonDocument(old).toJson());
        QVERIFY(of103.has_value() && of103->stampVersionMissing && of103->stagedVersion.isEmpty());
        QCOMPARE(of103->stagedAtMs, l.stagedAtMs);
        const auto odd = parseLedger(withKey(renderLedger(l), "stagedVersion", QStringLiteral("../2")));
        QVERIFY(odd.has_value() && !odd->stampVersionMissing && odd->stagedVersion.isEmpty());
        QVERIFY(read102(renderLedger(l)).has_value());   // a rolled-back wall still reads it
    }

    /// Ruling 857 (1): a 1.0.3 stamp dropped at the start (the ledger named 3.0.0, a bad download of it, while 2.0.0 was staged) is not lost for good:
    /// the next staging of 2.0.0 takes a stamp from that moment, and 49 hours later the update goes at 14:30. No stamp existed in between, so ruling 659's
    /// "never replaced by a worse one" is not touched.
    /// The first start (no feed) shows the drop itself, saved; the second (with the feed) the new stamp.
    /// On d27ff87: red (1.0.3 keeps the old stamp, so the first start's QCOMPARE of the stamp fails). Green from 9fdc6c7 on.
    void aDroppedStampComesBackWithTheNextStaging() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        const common::UtcMs now = s.clock.nowUtc();
        s.stage("2.0.0");
        UpdateLedger old;
        old.version = QStringLiteral("3.0.0");
        old.badDownloads = 1;
        old.lastVersion = QStringLiteral("1.0.0");
        old.stagedAtMs = now.ms - 49 * kHour;
        ledger103OnDisk(root, old);   // the form 1.0.3 writes: no key for the stamp's version
        s.hour = 14;
        s.feedUrl.clear();   // the first start without the feed: the drop alone
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 0);
        QCOMPARE(s.c->ledger().stagedAtMs, std::int64_t(-1));   // dropped: 3.0.0 is not the version staged (ruling 857)
        QVERIFY(s.c->ledger().stagedVersion.isEmpty());
        QVERIFY(!parseLedger(update::test::readAll(root.filePath(QStringLiteral("data/update-state.json"))))->stampVersionMissing);   // and saved so
        s.c->tick();
        QVERIFY(s.exits.empty());   // no grace from the dropped stamp
        connectTo(s, site);
        s.make().start();   // the next start, with the feed: 2.0.0 is staged again
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->ledger().stagedAtMs, now.ms);
        QCOMPARE(s.c->ledger().stagedVersion, QStringLiteral("2.0.0"));
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.clock.advanceMs(49 * kHour);
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    // ---- Rulings 668, 659 and 855 (Q10): "not staging again" in 1.0.4 ----

    /// The feed offers the waiting version again at the next start: what lies in staging\ is checked against the signed manifest of the kept package
    /// (every file hashed, the descriptor byte for byte, nothing more) and, being intact, is not written again. The log keeps "result=staged" (the
    /// rehearsal reads it) and says "again=verified". The stamp stays (ruling 659).
    /// Before the change (d27ff87): stagePackage extracts the package into staging.tmp\ again (files are made there) and renames it.
    void theSameVersionOfferedAgainIsNotWrittenAgain() {
        QTemporaryDir root, web, logs;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        const QString staging = root.filePath(QStringLiteral("update/staging"));
        std::int64_t stamp = -1;
        {
            Start s(root);
            connectTo(s, site);
            s.hour = 14;
            s.make().start();
            s.settle();
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
            stamp = s.c->ledger().stagedAtMs;
            QVERIFY(stamp >= 0);
        }
        const QMap<QString, QByteArray> before = tree(staging);
        QVERIFY(before.size() >= 2);
        BadDisk counting;   // no failures: it only counts the files made under staging.tmp
        // the logger, and the clock it reads, outlive the controller that writes to it, on every exit path (a failed QVERIFY too)
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        connectTo(s, site);
        s.ops = &counting;
        s.clock.advanceMs(24 * kHour);
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 2);
        QCOMPARE(counting.created, 0);
        QVERIFY(!QFile::exists(root.filePath(QStringLiteral("update/staging.tmp"))));
        QVERIFY(tree(staging) == before);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->ledger().stagedAtMs, stamp);
        const QStringList lines = logLines(logs.path(), "event=update.check");
        QCOMPARE(lines.size(), 1);
        QVERIFY2(lines.first().contains(QStringLiteral("installed=1.0.0 offered=2.0.0 result=staged")) && lines.first().contains(QStringLiteral("again=verified")),
                 qPrintable(lines.first()));
    }
    /// Ruling 659's last sentence: the operator's "check now" keeps today's behaviour and stages afresh, also over an intact staging\. A guard.
    void checkNowStagesAfresh() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        { Start s(root); connectTo(s, site); s.hour = 14; s.make().start(); s.settle(); }
        BadDisk counting;
        Start s(root);
        connectTo(s, site);
        s.ops = &counting;
        s.hour = 14;
        s.make().start();
        s.settle();
        const int automatic = counting.created;
        s.c->checkNow();
        s.settle();
        QCOMPARE(site.checks(), 3);
        QVERIFY(counting.created > automatic);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
    }
    /// Ruling 659 (b): whatever is wrong in staging\ is noticed by the check and staged afresh from the kept package, and the stamp of the version stays.
    /// The log names the check that failed. Each row damages one thing after the first start.
    /// Before the change (d27ff87): staged afresh as well (the rewrite at every start), but no line says it was damaged.
    /// The plan's other two rows of this check:
    ///  - a delta whose base file in app\ changed: no test here installs the lib.dll a delta of these tests needs; check 5 (the base files) is the one
    ///    function the full verification runs too (package.cpp checksOneToSix), and test_update_package.cpp delta (rows "base file modified", "base file missing") covers it;
    ///  - the kept package damaged while staging\ is intact: aDamagedDownloadIsFetchedAgainAndTheStagingKept below.
    void aDamagedStagingIsNoticedAndStagedAfresh_data() {
        QTest::addColumn<QString>("damage");
        QTest::newRow("a byte of a staged file") << QStringLiteral("byte");
        QTest::newRow("a staged file gone") << QStringLiteral("gone");
        QTest::newRow("the descriptor changed") << QStringLiteral("descriptor");
        QTest::newRow("a file the manifest does not list") << QStringLiteral("extra");
    }
    void aDamagedStagingIsNoticedAndStagedAfresh() {
        QFETCH(QString, damage);
        QTemporaryDir root, web, logs;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        const QString staging = root.filePath(QStringLiteral("update/staging"));
        const QString exe = staging + QStringLiteral("/files/mithnah.exe");
        std::int64_t stamp = -1;
        QMap<QString, QByteArray> good;
        {
            Start s(root);
            connectTo(s, site);
            s.hour = 14;
            s.make().start();
            s.settle();
            stamp = s.c->ledger().stagedAtMs;
            good = tree(staging);
        }
        if (damage == QLatin1String("byte")) {
            QByteArray b = update::test::readAll(exe);
            b[0] = static_cast<char>(b[0] ^ 1);
            write(exe, b);
        } else if (damage == QLatin1String("gone")) {
            QVERIFY(QFile::remove(exe));
        } else if (damage == QLatin1String("descriptor")) {
            QByteArray d = update::test::readAll(staging + QStringLiteral("/staging.txt"));
            const int at = d.indexOf("file ") + 5;
            d[at] = d[at] == '0' ? '1' : '0';   // one hex digit of the first hash
            write(staging + QStringLiteral("/staging.txt"), d);
        } else {
            write(staging + QStringLiteral("/files/extra.dll"), "not in the manifest");
        }
        // the logger, and the clock it reads, outlive the controller that writes to it, on every exit path (a failed QVERIFY too)
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        connectTo(s, site);
        s.clock.advanceMs(kHour);
        s.hour = 14;
        s.make().start();
        s.settle();
        QVERIFY(tree(staging) == good);
        QCOMPARE(s.c->ledger().stagedAtMs, stamp);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        const QStringList lines = logLines(logs.path(), "staged afresh");
        QCOMPARE(lines.size(), 1);
        QVERIFY2(lines.first().contains(QStringLiteral("staged 2.0.0 damaged")), qPrintable(lines.first()));
        QVERIFY(!logLines(logs.path(), "event=update.check").first().contains(QStringLiteral("again=verified")));
    }

    /// Ruling 857, the case that made the rule strict: 1.0.3 moved `version` to 3.0.0 (a bad download of it) and left 2.0.0's stamp of 49 hours ago.
    /// When 3.0.0 is then staged it must not inherit that stamp: it gets its own, and nothing goes at 14:30. The plan's first wording ("take `version`
    /// as the stamp's version") fails here. anotherVersionGetsItsOwnStamp is the same case with a ledger of this build.
    void aBadDownloadsVersionDoesNotInheritA103Stamp() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("3.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("3.0.0")));
        Start s(root);
        connectTo(s, site);
        const common::UtcMs now = s.clock.nowUtc();
        s.stage("2.0.0");
        UpdateLedger old;
        old.version = QStringLiteral("3.0.0");
        old.badDownloads = 1;
        old.lastVersion = QStringLiteral("1.0.0");
        old.stagedAtMs = now.ms - 49 * kHour;
        ledger103OnDisk(root, old);
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        QCOMPARE(s.c->ledger().stagedAtMs, now.ms);
        QCOMPARE(s.c->ledger().stagedVersion, QStringLiteral("3.0.0"));
        s.c->tick();
        QVERIFY(s.exits.empty());
    }

    /// The kept package damaged on the disk while staging\ is intact: the download checks the finished file against the feed's hash first
    /// (resumable_download.cpp, ruling 669) and fetches it again, and staging\, intact against the signed manifest, is not written.
    void aDamagedDownloadIsFetchedAgainAndTheStagingKept() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        const QString staging = root.filePath(QStringLiteral("update/staging"));
        const QString kept = root.filePath(QStringLiteral("update/downloads/2.0.0-full.mup"));
        { Start s(root); connectTo(s, site); s.hour = 14; s.make().start(); s.settle(); }
        const QMap<QString, QByteArray> before = tree(staging);
        QByteArray b = update::test::readAll(kept);
        b[b.size() / 2] = static_cast<char>(b[b.size() / 2] ^ 1);
        write(kept, b);
        BadDisk counting;
        Start s(root);
        connectTo(s, site);
        s.ops = &counting;
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 2);
        QCOMPARE(counting.created, 0);
        QVERIFY(tree(staging) == before);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
    }

    // ---- Rulings 752 and 855 (Q4, Q5): a request is for its version, and the staged version does not go back ----

    /// Ruling 752 (N2): the stick's «نعم» staged 3.0.0; the feed offers 2.0.0, newer than the installed 1.0.0 and signed. Neither the automatic check nor
    /// «افحص الآن» puts the older one in its place: nothing is downloaded, 3.0.0 stays staged, and the request installs 3.0.0.
    /// Before the change (d27ff87): choosePackage looks at the installed version only, 2.0.0 is staged over 3.0.0, and the request arms 2.0.0.
    void anOlderFeedVersionDoesNotReplaceTheSticks_data() {
        QTest::addColumn<bool>("byOperator");
        QTest::newRow("the automatic check") << false;
        QTest::newRow("check now") << true;
    }
    void anOlderFeedVersionDoesNotReplaceTheSticks() {
        QFETCH(bool, byOperator);
        QTemporaryDir root, web, usb;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        s.autoOn = false;   // no look online at the start: the stick comes first
        s.hour = 14;
        s.prayers = {s.wallNow()};   // the request waits for the prayer
        s.make().start();
        s.settle();
        s.c->stageFromUsb(package(usb, QStringLiteral("stick.mup"), QStringLiteral("3.0.0")), QStringLiteral("3.0.0"));
        s.settle();
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        if (byOperator) {
            s.c->checkNow();
        } else {
            s.autoOn = true;
            s.c->autoEnabledChanged();
        }
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 0);
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        const auto staged = update::readStaged(s.updateDir());
        QVERIFY(staged.ok() && staged.value() && staged.value()->version == (Version{3, 0, 0}));
        s.prayers.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(update::test::readAll(s.updateDir() + QStringLiteral("/armed")).contains("version 3.0.0\n"));
    }

    /// Ruling 752: a request names its version. "Install now" for 2.0.0, waiting for the prayer; meanwhile staging\ holds 2.1.0 (any way: the request
    /// was not given for it). When the prayer is over nothing is armed, the request is dropped with a log line, and the button is offered again.
    /// Before the change (d27ff87): armStagedUpdate marks whatever is staged, and the request installs 2.1.0.
    void aRequestIsForItsVersion() {
        QTemporaryDir root, logs;
        // the logger, and the clock it reads, outlive the controller that writes to it, on every exit path (a failed QVERIFY too)
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        s.stage("2.0.0");
        s.hour = 14;
        s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        s.c->installNow();
        QCOMPARE(int(s.c->status().wait), int(settings::UpdateStatus::Wait::AfterPrayer));
        s.stage("2.1.0");
        s.prayers.clear();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        const QStringList lines = logLines(logs.path(), "operator request dropped");
        QCOMPARE(lines.size(), 1);
        QVERIFY2(lines.first().contains(QStringLiteral("operator request dropped 2.0.0: another version staged (2.1.0)")), qPrintable(lines.first()));
        QCOMPARE(s.c->status().version, QStringLiteral("2.1.0"));
        QCOMPARE(int(s.c->status().wait), int(settings::UpdateStatus::Wait::None));   // the button again: nobody asked for 2.1.0
        s.c->tick();
        QVERIFY(s.exits.empty());   // 14:30, no grace for 2.1.0: the scheduled rules only
    }

    /// Ruling 855 Q4: while a request stands for 2.0.0, the automatic check does not put 3.0.0 in its place, although it is newer; the request installs
    /// 2.0.0. «افحص الآن» may: then 3.0.0 is staged and the request for 2.0.0 is dropped with its log line.
    /// Before the change (d27ff87): the automatic check stages 3.0.0 and the request arms it; "check now" drops nothing and says nothing.
    void aStandingRequestKeepsItsVersionFromTheFeed_data() {
        QTest::addColumn<bool>("byOperator");
        QTest::newRow("the automatic check") << false;
        QTest::newRow("check now") << true;
    }
    void aStandingRequestKeepsItsVersionFromTheFeed() {
        QFETCH(bool, byOperator);
        QTemporaryDir root, web, logs;
        Site site;
        // the logger, and the clock it reads, outlive the controller that writes to it, on every exit path (a failed QVERIFY too)
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        connectTo(s, site);
        s.autoOn = false;
        s.stage("2.0.0");
        s.hour = 14;
        s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        s.c->installNow();
        QCOMPARE(int(s.c->status().wait), int(settings::UpdateStatus::Wait::AfterPrayer));
        offer(site, QStringLiteral("3.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("3.0.0")));
        if (byOperator) {
            s.c->checkNow();
        } else {
            s.autoOn = true;
            s.c->autoEnabledChanged();
        }
        s.settle();
        QCOMPARE(site.checks(), 1);
        const QStringList dropped = logLines(logs.path(), "operator request dropped 2.0.0");
        if (!byOperator) {
            QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 0);
            QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
            QVERIFY(dropped.isEmpty());
            const QStringList check = logLines(logs.path(), "event=update.check");
            QVERIFY2(!check.isEmpty() && check.last().contains(QStringLiteral("offered=3.0.0 result=skipped")), qPrintable(check.join('\n')));
            s.prayers.clear();
            s.c->tick();
            QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
            QVERIFY(update::test::readAll(s.updateDir() + QStringLiteral("/armed")).contains("version 2.0.0\n"));
            return;
        }
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        QCOMPARE(dropped.size(), 1);
        QVERIFY2(dropped.first().contains(QStringLiteral("another version staged (3.0.0)")), qPrintable(dropped.first()));
    }

    /// Guard (row 57): with no request standing, a newer version from the feed replaces the staged one, as before.
    void aNewerFeedVersionWithoutARequestIsStaged() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("3.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("3.0.0")));
        Start s(root);
        connectTo(s, site);
        s.stage("2.0.0");
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 1);
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        const auto staged = update::readStaged(s.updateDir());
        QVERIFY(staged.ok() && staged.value() && staged.value()->version == (Version{3, 0, 0}));
    }

    /// Ruling 859 C (3): "install now" with nothing staged takes a request that names no version. The next staging drops it: the settings show the button
    /// again (no wait that says it was asked for), and the version prepared meanwhile goes by the scheduled rules only.
    void aRequestWithoutAVersionGivesTheButtonBack() {
        using W = settings::UpdateStatus::Wait;
        QTemporaryDir root, web, logs;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        connectTo(s, site);
        s.autoOn = false;   // nothing online at the start: nothing is staged when he presses
        s.hour = 14;
        s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        QVERIFY(!s.c->staged());
        s.c->installNow();
        QVERIFY(s.exits.empty());
        s.autoOn = true;
        s.c->autoEnabledChanged();   // the automatic check stages 2.0.0
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
        QCOMPARE(int(s.c->status().wait), int(W::None));   // the button; not AfterPrayer, which would say he asked
        QCOMPARE(logLines(logs.path(), "operator request dropped").size(), 1);
        s.prayers.clear();
        s.c->tick();
        QVERIFY(s.exits.empty());   // 14:30, no grace for a stamp taken now: the scheduled rules only
        QVERIFY(!s.armed());
        QCOMPARE(int(s.c->status().wait), int(W::None));
    }

    /// Ruling 855 Q5: the stick's «نعم» to 2.0.0, older than the staged 3.0.0 and newer than the installed 1.0.0, is the person's act: 2.0.0 is staged
    /// and the request names it. The next automatic check (the feed still offers 3.0.0) does not take it back while the request stands, and 2.0.0 installs.
    /// Before the change (d27ff87): the stick is staged (a guard), but the next check puts 3.0.0 back and the request arms 3.0.0.
    void aStickOlderThanTheStagedOneIsThePersonsAct() {
        QTemporaryDir root, web, usb;
        Site site;
        offer(site, QStringLiteral("3.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("3.0.0")));
        Start s(root);
        connectTo(s, site);
        s.hour = 14;
        s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().version, QStringLiteral("3.0.0"));
        s.c->stageFromUsb(package(usb, QStringLiteral("stick.mup"), QStringLiteral("2.0.0")), QStringLiteral("2.0.0"));
        s.settle();
        QCOMPARE(s.ends.size(), size_t(1));
        QCOMPARE(s.ends.back().prepared, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
        s.uptime += UpdateController::kCheckEveryMs + 1;   // the daily look online is due
        s.c->autoEnabledChanged();
        s.settle();
        QCOMPARE(site.checks(), 2);
        QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
        s.prayers.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(update::test::readAll(s.updateDir() + QStringLiteral("/armed")).contains("version 2.0.0\n"));
    }

    // ---- Row 58 (rulings 725, 855 Q8): a process that cannot install says so ----

    /// Ruling 725: started without the launcher, the update is prepared and the status says it cannot install here: wait NotHere, before every other
    /// reason, also once he has pressed "install now" (the settings show no button then; the press can still come from a stale screen).
    /// Before the change: wait None (the settings say «جاهز، ويُثبَّت في وقت هادئ» and offer a button that does nothing).
    void aProcessWithoutALauncherSaysItCannotInstall_data() {
        QTest::addColumn<bool>("nearPrayer");
        QTest::newRow("nothing holds it") << false;
        QTest::newRow("near a prayer") << true;
    }
    void aProcessWithoutALauncherSaysItCannotInstall() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(bool, nearPrayer);
        QTemporaryDir root;
        Start s(root);
        s.launcher = false;
        s.stage("2.0.0");
        s.hour = 14;
        if (nearPrayer) s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(int(s.c->status().wait), int(W::NotHere));
        s.c->installNow();
        QCOMPARE(int(s.c->status().wait), int(W::NotHere));
        s.prayers.clear();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QCOMPARE(int(s.c->status().wait), int(W::NotHere));
    }

    /// Ruling 862: where nothing can install (no launcher) no request is taken or saved, by any path. Under the launcher afterwards, the staged version
    /// goes by the scheduled rules: not at 14:00, at the night window.
    /// Before the change (c5607b1): the request is saved, and the next start under the launcher installs it at 14:00, "at the opening" (855 Q8 refused that).
    void noRequestIsTakenWhereNothingCanInstall_data() {
        QTest::addColumn<QString>("by");
        QTest::newRow("the stick's yes") << QStringLiteral("stick");
        QTest::newRow("check now") << QStringLiteral("check");
        QTest::newRow("install now from a stale screen") << QStringLiteral("install");
    }
    void noRequestIsTakenWhereNothingCanInstall() {
        QFETCH(QString, by);
        QTemporaryDir root, web, usb;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        {
            Start s(root);
            s.launcher = false;
            s.trusted = update::test::trustA();
            if (by == QLatin1String("check")) {
                connectTo(s, site);
                s.autoOn = false;
            }
            if (by == QLatin1String("install")) s.stage("2.0.0");
            s.hour = 14;
            s.make().start();
            s.settle();
            if (by == QLatin1String("stick")) s.c->stageFromUsb(package(usb, QStringLiteral("stick.mup"), QStringLiteral("2.0.0")), QStringLiteral("2.0.0"));
            else if (by == QLatin1String("check")) s.c->checkNow();
            else s.c->installNow();
            s.settle();
            QVERIFY(s.c->staged());
            QVERIFY(s.exits.empty());
        }
        QVERIFY2(ledgerJson(root).value(QStringLiteral("requestVersion")).toString().isEmpty(), QJsonDocument(ledgerJson(root)).toJson().constData());
        Start s(root);
        s.hour = 14;
        s.make().start();
        s.settle();
        s.c->tick();
        QVERIFY(s.exits.empty());   // not at the opening
        QCOMPARE(int(s.c->status().wait), int(settings::UpdateStatus::Wait::None));   // the button: nobody has asked here
        s.hour = 2;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});   // the scheduled rules
    }

    /// Ruling 862: a request saved by a process that could install is not touched by a later one that cannot: not restored, so not dropped (here by an
    /// unset clock in that process). Under the launcher again, it stands as it was told.
    /// The "install now" pressed in that process never reaches takeArm: the screen showed NotHere (hold None) and the clock is Unset, so installNow takes
    /// nothing; the guard in takeArm is exercised by noRequestIsTakenWhereNothingCanInstall.
    /// Before the change: the process without the launcher restores it, and its first tick drops it (clock_unset); the third start has no request.
    void aProcessThatCannotInstallLeavesASavedRequest() {
        QTemporaryDir root;
        {
            Start s(root);
            s.stage("2.0.0");
            s.hour = 14;
            s.hold = update::ClockHold::LostAtRestart;
            s.prayers = {s.wallNow()};
            s.make().start();
            s.settle();
            s.c->installNow();
            QVERIFY(s.exits.empty());
        }
        const QByteArray saved = update::test::readAll(root.filePath(QStringLiteral("data/update-state.json")));
        QCOMPARE(ledgerJson(root).value(QStringLiteral("requestHold")).toString(), QStringLiteral("lost"));
        {
            Start s(root);
            s.launcher = false;
            s.hour = 14;
            s.hold = update::ClockHold::Unset;
            s.timeTrusted = false;
            s.make().start();
            s.settle();
            QCOMPARE(int(s.c->status().wait), int(settings::UpdateStatus::Wait::NotHere));
            s.c->installNow();
            s.c->tick();
            QVERIFY(s.exits.empty());
        }
        QCOMPARE(update::test::readAll(root.filePath(QStringLiteral("data/update-state.json"))), saved);
        Start s(root);
        s.hour = 14;
        s.hold = update::ClockHold::LostAtRestart;
        s.make().start();
        s.settle();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});   // it was told under that hold, and stands (ruling 751)
    }

    // ---- Row 56 (rulings 717, 751, 855 Q1 Q2): the operator's request is kept in the ledger, and consumed before the exit ----

    /// Row 56: "install now" (or the stick's «نعم») at 14:00 waits for the prayer; the PC is switched off and on. The request is in the ledger, the settings
    /// say again what it waits for (not the button), and it installs once the prayer is over.
    /// Before the change (b5a4683 and later): the request lives in memory only; after the restart the button is back and nothing installs before the night.
    void aRequestSurvivesARestart_data() {
        QTest::addColumn<bool>("stick");
        QTest::newRow("install now") << false;
        QTest::newRow("the stick's yes") << true;
    }
    void aRequestSurvivesARestart() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(bool, stick);
        QTemporaryDir root, usb;
        {
            Start s(root);
            s.trusted = update::test::trustA();
            s.hour = 14;
            s.prayers = {s.wallNow()};
            if (!stick) s.stage("2.0.0");
            s.make().start();
            s.settle();
            if (stick) s.c->stageFromUsb(package(usb, QStringLiteral("stick.mup"), QStringLiteral("2.0.0")), QStringLiteral("2.0.0"));
            else s.c->installNow();
            s.settle();
            QVERIFY(s.exits.empty());
            QCOMPARE(int(s.c->status().wait), int(W::AfterPrayer));
        }
        const QJsonObject saved = ledgerJson(root);
        QCOMPARE(saved.value(QStringLiteral("requestVersion")).toString(), QStringLiteral("2.0.0"));
        QCOMPARE(saved.value(QStringLiteral("requestHold")).toString(), QStringLiteral("none"));
        Start s(root);
        s.trusted = update::test::trustA();
        s.hour = 14;
        s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(int(s.c->status().wait), int(W::AfterPrayer));   // the line he was shown before, not the button
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.prayers.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(update::test::readAll(s.updateDir() + QStringLiteral("/armed")).contains("version 2.0.0\n"));
        QVERIFY(noRequestOnDisk(root));   // consumed in the save before the exit
    }

    /// Row 56, the danger it must not bring back: a request bypasses the one-arming-per-night rule and the stop after three cut builds. So it is consumed
    /// in the same durable save that comes before the marker; a launcher that could not build brings the app back to the scheduled rules only.
    /// Before the change the key is not written at all (the test is red on that; the no-exit part holds today, as the request is never saved).
    void aRequestIsConsumedBeforeTheExit() {
        QTemporaryDir root;
        {
            Start s(root);
            s.stage("2.0.0");
            s.hour = 14;
            s.make().start();
            s.settle();
            s.c->installNow();
            QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        }
        QVERIFY2(noRequestOnDisk(root), QJsonDocument(ledgerJson(root)).toJson().constData());
        QFile::remove(root.filePath(QStringLiteral("update/armed")));   // the launcher could not build it, and started the app again
        QTemporaryDir logs;
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 1));
        s.hour = 14;
        s.make().start();
        s.settle();
        s.c->tick();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        QVERIFY(logLines(logs.path(), "operator request ended").isEmpty());   // ruling 861: none stood, so none ended
    }

    /// Row 56 with ruling 752: a saved request is for its version. Another version staged before the restart, or none, drops it at the start, with a
    /// log line; the ledger forgets it.
    /// Before the change: no request is saved, so no line says it was dropped.
    void aRequestDoesNotOutliveItsVersion_data() {
        QTest::addColumn<QString>("then");
        QTest::addColumn<QString>("why");
        QTest::newRow("2.1.0 staged meanwhile") << QStringLiteral("another") << QStringLiteral("another version staged (2.1.0)");
        QTest::newRow("staging\\ thrown away") << QStringLiteral("gone") << QStringLiteral("nothing staged");
        // critical-reviewer minor on U5: a staged version the launcher would refuse is there, only not offered. Before: "nothing staged"
        QTest::newRow("2.0.0 barred meanwhile") << QStringLiteral("barred") << QStringLiteral("not offered (bad_version)");
    }
    void aRequestDoesNotOutliveItsVersion() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(QString, then);
        QFETCH(QString, why);
        QTemporaryDir root, logs;
        {
            Start s(root);
            s.stage("2.0.0");
            s.hour = 14;
            s.prayers = {s.wallNow()};
            s.make().start();
            s.settle();
            s.c->installNow();
            QVERIFY(s.exits.empty());
        }
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        if (then == QLatin1String("another")) s.stage("2.1.0");
        else if (then == QLatin1String("gone")) QVERIFY(QDir(s.updateDir() + QStringLiteral("/staging")).removeRecursively());
        else write(s.updateDir() + QStringLiteral("/bad-versions.txt"), "mithnah-bad-versions 1\n2.0.0\n");
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(int(s.c->status().wait), int(W::None));
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        const QStringList lines = logLines(logs.path(), "operator request dropped");
        QCOMPARE(lines.size(), 1);
        QVERIFY2(lines.first().contains(QStringLiteral("operator request dropped 2.0.0: ") + why), qPrintable(lines.first()));
        QVERIFY(noRequestOnDisk(root));
    }

    /// Rulings 751 and 855 Q2: a request made while the screen said the time would not survive the restart is saved with that hold. After the restart the
    /// clock is unset: the request is dropped with its line. Or the clock comes back clean: then it stands, and installs.
    /// Before the change: nothing is saved; no line, and the clean row does not install (14:30, the scheduled rules).
    void aRequestMadeUnderAPhoneTimeDiesWithTheTime_data() {
        QTest::addColumn<bool>("clean");
        QTest::newRow("the clock unset after the restart") << false;
        QTest::newRow("the clock back clean") << true;
    }
    void aRequestMadeUnderAPhoneTimeDiesWithTheTime() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(bool, clean);
        QTemporaryDir root, logs;
        {
            Start s(root);
            s.stage("2.0.0");
            s.hour = 14;
            s.hold = update::ClockHold::LostAtRestart;
            s.prayers = {s.wallNow()};
            s.make().start();
            s.settle();
            QCOMPARE(int(s.c->status().wait), int(W::ClockLostAtRestart));
            s.c->installNow();
            QVERIFY(s.exits.empty());
            QCOMPARE(int(s.c->status().wait), int(W::AfterPrayer));
        }
        QCOMPARE(ledgerJson(root).value(QStringLiteral("requestHold")).toString(), QStringLiteral("lost"));
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        Start s(root);
        s.logger = &logger;
        s.hour = 14;
        if (!clean) {
            s.hold = update::ClockHold::Unset;
            s.timeTrusted = false;
        }
        s.make().start();
        s.settle();
        s.c->tick();
        if (clean) {
            QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
            return;
        }
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        QCOMPARE(int(s.c->status().wait), int(W::ClockUnset));
        QCOMPARE(logLines(logs.path(), "operator request dropped 2.0.0: clock_unset").size(), 1);
        QVERIFY(noRequestOnDisk(root));
    }

    /// Ruling 855 Q1: a saved request has no time limit, and a restored one passes every check a fresh one passes: row 54's filter (a version the
    /// launcher would refuse), the clock's hold, a prayer, the screen held by the settings.
    /// Before the change: nothing is restored; the rows that install once the check clears stay without an exit.
    void aRestoredRequestPassesEveryCheck_data() {
        QTest::addColumn<QString>("check");
        QTest::newRow("row 54's filter") << QStringLiteral("filter");
        QTest::newRow("the clock's hold") << QStringLiteral("hold");
        QTest::newRow("a prayer") << QStringLiteral("prayer");
        QTest::newRow("the settings open") << QStringLiteral("screen");
    }
    void aRestoredRequestPassesEveryCheck() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(QString, check);
        QTemporaryDir root;
        {
            Start s(root);
            s.stage("2.0.0");
            s.hour = 14;
            s.prayers = {s.wallNow()};
            s.make().start();
            s.settle();
            s.c->installNow();
            QVERIFY(s.exits.empty());
        }
        Start s(root);
        s.hour = 14;
        s.clock.advanceMs(3LL * 24 * 3600 * 1000);   // days later: no time limit (Q1)
        if (check == QLatin1String("filter")) write(s.updateDir() + QStringLiteral("/bad-versions.txt"), "mithnah-bad-versions 1\n2.0.0\n");
        if (check == QLatin1String("hold")) {
            s.hold = update::ClockHold::Unset;
            s.timeTrusted = false;
        }
        if (check == QLatin1String("prayer")) s.prayers = {s.wallNow()};
        if (check == QLatin1String("screen")) s.holder = QStringLiteral("settings");
        s.make().start();
        s.settle();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        if (check == QLatin1String("filter") || check == QLatin1String("hold")) {
            s.c->tick();
            QVERIFY(s.exits.empty());
            QVERIFY(noRequestOnDisk(root));
            return;
        }
        QCOMPARE(int(s.c->status().wait), int(check == QLatin1String("prayer") ? W::AfterPrayer : W::CloseSettings));
        s.prayers.clear();
        s.holder.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    /// Row 56: any result of the launcher ends a saved request (the version it was for is done, gone, or has been tried). Postponed included: the request
    /// was consumed when it armed, and a request left over must not bypass the back-off (rulings 65, 89).
    /// Ruling 861: and one line says so, `operator request ended result=<the result>`, so that support can tell why an asked install did not come.
    /// Before the change: the key is not written (the start saves the ledger for the result without it). Before ruling 861's change (c5607b1): no line.
    void anApplyResultEndsTheRequest_data() {
        QTest::addColumn<QByteArray>("last");
        QTest::addColumn<QString>("word");
        QTest::newRow("confirmed") << result("confirmed", "2.0.0", "-") << QStringLiteral("confirmed");
        QTest::newRow("rolled back") << result("rolled-back", "2.0.0", "trial.crash") << QStringLiteral("rolled-back");
        QTest::newRow("rejected") << result("rejected", "2.0.0", "staging.hash_mismatch", 1) << QStringLiteral("rejected");
        QTest::newRow("base mismatch") << result("base-mismatch", "2.0.0", "staging.base_mismatch") << QStringLiteral("base-mismatch");
        QTest::newRow("postponed") << result("postponed", "2.0.0", "build_interrupted", 1) << QStringLiteral("postponed");
    }
    void anApplyResultEndsTheRequest() {
        QFETCH(QByteArray, last);
        QFETCH(QString, word);
        QTemporaryDir root, logs;
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        UpdateLedger l;
        l.version = QStringLiteral("2.0.0");
        ledgerOnDisk(root, l);
        requestOnDisk(root, QStringLiteral("2.0.0"), QStringLiteral("none"));
        Start s(root);
        s.logger = &logger;
        s.stage("2.0.0");
        s.lastResult(last);
        s.hour = 14;
        s.make().start();
        s.settle();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY2(noRequestOnDisk(root), QJsonDocument(ledgerJson(root)).toJson().constData());
        const QStringList lines = logLines(logs.path(), "operator request ended");
        QCOMPARE(lines.size(), 1);
        QVERIFY2(lines.first().contains(QStringLiteral("operator request ended result=") + word), qPrintable(lines.first()));
    }

    /// Critical-reviewer, U5 minor 1: a last-result.txt that could not be deleted is read again at every start. The same file, already applied (the ledger
    /// already records it), does not end a request saved after it, and writes no "ended" line; else row 56 fails silently on such a PC. The late
    /// "confirmed" of the running version (ruling 689: the launcher may write it after the app has looked) counts as read once its version has run here.
    /// Before the change (0fd33a1): every re-read forgets the request and writes the line.
    void aResultReadAgainLeavesTheRequest_data() {
        QTest::addColumn<QByteArray>("last");
        QTest::addColumn<QString>("kind");
        QTest::newRow("rejected, count 1, recorded") << result("rejected", "2.0.0", "staging.hash_mismatch", 1) << QStringLiteral("rejected");
        QTest::newRow("postponed, count 1, recorded") << result("postponed", "2.0.0", "build_interrupted", 1) << QStringLiteral("postponed");
        QTest::newRow("base mismatch, recorded") << result("base-mismatch", "2.0.0", "staging.base_mismatch") << QStringLiteral("base");
        QTest::newRow("rolled back 1.5.0, recorded") << result("rolled-back", "1.5.0", "trial.crash") << QStringLiteral("rolled");
        QTest::newRow("confirmed 1.0.0, which has run here") << result("confirmed", "1.0.0", "-") << QStringLiteral("confirmed");
    }
    void aResultReadAgainLeavesTheRequest() {
        QFETCH(QByteArray, last);
        QFETCH(QString, kind);
        QTemporaryDir root, logs;
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        UpdateLedger l;   // what the first reading of the file wrote
        l.version = QStringLiteral("2.0.0");
        l.lastVersion = QStringLiteral("1.0.0");
        if (kind == QLatin1String("rejected")) l.discards = 1;
        if (kind == QLatin1String("postponed")) l.buildsCut = 1;
        if (kind == QLatin1String("base")) l.fullOnly = true;
        if (kind == QLatin1String("rolled")) l.failedVersion = QStringLiteral("1.5.0");
        ledgerOnDisk(root, l);
        requestOnDisk(root, QStringLiteral("2.0.0"), QStringLiteral("none"));   // asked for in the run after that reading
        Start s(root);
        s.logger = &logger;
        s.stage("2.0.0");
        s.lastResult(last);   // the same file: it could not be deleted
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(ledgerJson(root).value(QStringLiteral("requestVersion")).toString(), QStringLiteral("2.0.0"));
        QVERIFY(logLines(logs.path(), "operator request ended").isEmpty());
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});   // the request still stands
    }

    /// Ruling 866 (1): the launcher confirms the running 1.0.0 after its trial run (ruling 689: written after the app has looked, so read in a later run of
    /// 1.0.0, whose ledger already says lastVersion 1.0.0). In that trial run 2.0.0 was staged and asked for. The confirmation ends only what is about 1.0.0 or
    /// older: the request for 2.0.0 survives without an "ended" line, and still passes every check (here a prayer) before it installs.
    /// A guard of f137bdd's Confirmed rule: green on f137bdd and after.
    void aRequestForTheNextVersionOutlivesTheConfirmationOfTheRunningOne() {
        QTemporaryDir root, logs;
        common::FakeClock logClock{common::UtcMs{1797200000000}, 10800};
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(logClock, lo);
        QVERIFY(logger.open().ok());
        UpdateLedger l;   // what the trial run of 1.0.0 saved
        l.lastVersion = QStringLiteral("1.0.0");
        l.version = QStringLiteral("2.0.0");
        ledgerOnDisk(root, l);
        requestOnDisk(root, QStringLiteral("2.0.0"), QStringLiteral("none"));
        Start s(root);
        s.logger = &logger;
        s.stage("2.0.0");
        s.lastResult(result("confirmed", "1.0.0", "-"));   // the late confirmation of the running version
        s.hour = 14;
        s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        QCOMPARE(ledgerJson(root).value(QStringLiteral("requestVersion")).toString(), QStringLiteral("2.0.0"));
        QVERIFY(logLines(logs.path(), "operator request ended").isEmpty());
        QCOMPARE(int(s.c->status().wait), int(settings::UpdateStatus::Wait::AfterPrayer));
        s.c->tick();
        QVERIFY(s.exits.empty());   // every check: the prayer holds it
        s.prayers.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        QVERIFY(update::test::readAll(s.updateDir() + QStringLiteral("/armed")).contains("version 2.0.0\n"));
    }

    /// Guard (row 56): a saved request whose hold cannot be read is not restored (the reading errs towards "no request"). Green before and after.
    void aRequestWithAnUnreadableHoldIsNotRestored() {
        QTemporaryDir root;
        UpdateLedger l;
        l.version = QStringLiteral("2.0.0");
        ledgerOnDisk(root, l);
        requestOnDisk(root, QStringLiteral("2.0.0"), QStringLiteral("maybe"));
        Start s(root);
        s.stage("2.0.0");
        s.hour = 14;
        s.make().start();
        s.settle();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
    }

    /// What the repeated staging is for: a prepared file damaged on the disk is put right at the next start, before the launcher meets it.
    /// A guard: red if a version already staged were not staged again.
    void aDamagedStagingIsPutRightAtTheNextStart() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        const QString exe = root.filePath(QStringLiteral("update/staging/files/mithnah.exe"));
        for (int n = 0; n < 2; ++n) {
            Start s(root);
            connectTo(s, site);
            s.make().start();
            s.settle();
            QCOMPARE(update::test::readAll(exe), QByteArray("mithnah.exe 2.0.0"));
            write(exe, QByteArray(17, '\0'));   // zeros after a power cut
        }
    }

    // ---- Rulings 611, 617, 618: a USB staging gives its own answer, and only the version the person confirmed is staged ----

    /// Prepared; refused, with an older update prepared (the status says "ready" for that one); pulled out; a misfit, told before the look
    /// online that follows it. One answer each, with its own code and version. On c9e4346 there is no such answer.
    void everyUsbStagingReportsItself() {
        QTemporaryDir root, usb;
        Site site;   // serves nothing: offline
        Start s(root);
        connectTo(s, site);
        s.autoOn = false;
        s.make().start();
        int checksAtTheAnswer = -1;
        QObject::connect(s.c.get(), &UpdateController::usbStagingEnded, s.c.get(), [&](const UsbStagingEnd&) { checksAtTheAnswer = site.checks(); });
        struct Row {
            QString path, asked, prepared;
            std::string code;
        };
        const std::vector<Row> rows{
            {package(usb, QStringLiteral("good.mup"), QStringLiteral("2.0.0")), QStringLiteral("2.0.0"), QStringLiteral("2.0.0"), ""},
            {package(usb, QStringLiteral("foreign.mup"), QStringLiteral("3.0.0"), QString(), update::test::testSeed("test-key-b")), QStringLiteral("3.0.0"),
             QString(), update::errors::kBadSignature},
            {usb.filePath(QStringLiteral("pulled-out.mup")), QStringLiteral("3.1.0"), QString(), update::errors::kOpenFailed},
            {package(usb, QStringLiteral("misfit.mup"), QStringLiteral("3.2.0"), QStringLiteral("0.9.0")), QStringLiteral("3.2.0"), QString(),
             update::errors::kWrongBase},
        };
        for (size_t i = 0; i < rows.size(); ++i) {
            s.c->stageFromUsb(rows[i].path, rows[i].asked);
            s.settle();
            QCOMPARE(s.ends.size(), i + 1);
            QVERIFY(!s.ends[i].busy);
            QCOMPARE(s.ends[i].code, rows[i].code);
            QCOMPARE(s.ends[i].asked, rows[i].asked);
            QCOMPARE(s.ends[i].prepared, rows[i].prepared);
            QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
        }
        QCOMPARE(checksAtTheAnswer, 0);
        QCOMPARE(site.checks(), 1);
    }
    /// A «نعم» while the app checks online: "busy", said inside the call and changing nothing; asked again when the check is over, it is carried
    /// out. On c9e4346 the call returns without a word.
    void busyIsSaidAtOnce() {
        QTemporaryDir root, usb;
        Site site;
        Start s(root);
        connectTo(s, site);
        std::function<void()> held;
        s.runAsync = [&held](std::function<void()> work) { held = std::move(work); };
        s.make().start();
        QVERIFY(held);   // the check at the start
        const UpdateLedger before = s.c->ledger();
        const QString stick = package(usb, QStringLiteral("good.mup"), QStringLiteral("2.0.0"));
        s.c->stageFromUsb(stick, QStringLiteral("2.0.0"));
        QCOMPARE(s.ends.size(), size_t(1));
        QVERIFY(s.ends[0].busy);
        QCOMPARE(s.ends[0].code, std::string());
        QCOMPARE(s.ends[0].asked, QStringLiteral("2.0.0"));
        QCOMPARE(s.ends[0].prepared, QString());
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Checking);
        QVERIFY(s.c->ledger() == before);
        std::exchange(held, nullptr)();
        s.settle();
        QCOMPARE(s.ends.size(), size_t(1));   // the check's own end is not the stick's
        s.c->stageFromUsb(stick, QStringLiteral("2.0.0"));
        QVERIFY(held);
        std::exchange(held, nullptr)();
        s.settle();
        QCOMPARE(s.ends.size(), size_t(2));
        QCOMPARE(s.ends[1].prepared, QStringLiteral("2.0.0"));
        QVERIFY(s.c->staged());
    }
    /// The stick holds another good package than the one confirmed. An update prepared by the app stays byte for byte, with its kept copy, and
    /// the ledger with it; the refused «نعم» is nobody's request (14:30 does not arm), and the night goes ahead with the earlier update. With
    /// nothing prepared before, nothing is prepared after. On c9e4346 the other package is staged and armed at the next minute.
    void aSwappedStickLeavesThePreparedUpdate_data() {
        QTest::addColumn<bool>("prepared");
        QTest::newRow("an update prepared before") << true;
        QTest::newRow("nothing prepared") << false;
    }
    void aSwappedStickLeavesThePreparedUpdate() {
        QFETCH(bool, prepared);
        QTemporaryDir root, web, usb;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        s.trusted = update::test::trustA();
        if (prepared) connectTo(s, site);
        s.hour = 14;
        s.make().start();
        s.settle();
        QCOMPARE(s.c->staged(), prepared);
        const auto files = tree(root.path());   // staging, the kept copy and the state file
        const UpdateLedger ledger = s.c->ledger();
        const settings::UpdateStatus before = s.c->status();
        QCOMPARE(before.phase, prepared ? settings::UpdateStatus::Phase::Ready : settings::UpdateStatus::Phase::Idle);
        s.c->stageFromUsb(package(usb, QStringLiteral("swapped.mup"), QStringLiteral("3.0.0")), QStringLiteral("2.5.0"));
        s.settle();
        QCOMPARE(s.ends.size(), size_t(1));
        QCOMPARE(s.ends[0].code, std::string(update::errors::kNotConfirmed));
        QCOMPARE(s.ends[0].asked, QStringLiteral("2.5.0"));
        QCOMPARE(s.ends[0].prepared, QString());
        QCOMPARE(tree(root.path()), files);
        QVERIFY(s.c->ledger() == ledger);
        QCOMPARE(s.c->status().phase, before.phase);
        QCOMPARE(s.c->status().version, before.version);
        QCOMPARE(s.c->status().errorCode, std::string());
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.hour = 2;
        s.c->tick();
        QCOMPARE(s.exits, prepared ? std::vector<int>{mithnah::launcher::kExitApplyUpdate} : std::vector<int>());
    }
    /// Three swapped sticks are not three bad packages: the code of the swap each time, no count, no stop.
    /// On c9e4346 each is staged. A guard against counting it: red if the refusal were taken for a bad package.
    void threeSwapsAreNotABadVersion() {
        QTemporaryDir root, usb;
        Start s(root);
        s.trusted = update::test::trustA();
        s.make().start();
        UpdateLedger fresh;
        fresh.lastVersion = QStringLiteral("1.0.0");
        const QString swapped = package(usb, QStringLiteral("swapped.mup"), QStringLiteral("3.0.0"));
        for (size_t n = 1; n <= size_t(kMaxBadDownloads); ++n) {
            s.c->stageFromUsb(swapped, QStringLiteral("2.0.0"));
            s.settle();
            QCOMPARE(s.ends.size(), n);
            QCOMPARE(s.ends.back().code, std::string(update::errors::kNotConfirmed));
            QVERIFY(s.c->ledger() == fresh);
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Idle);
        }
        QVERIFY(QFile::exists(swapped));
        QVERIFY(!s.c->staged());
    }
    /// What the settings said before the stick, they say after it, with its reason. On c9e4346: prepared.
    void aSwapPutsThePhaseBack_data() {
        QTest::addColumn<bool>("stopped");
        QTest::addColumn<QString>("code");
        QTest::newRow("a failed check") << false << QString::fromLatin1(update::errors::kTransport);
        QTest::newRow("a stopped version") << true << QString::fromLatin1(kErrUpdateNeedsAttention);
    }
    void aSwapPutsThePhaseBack() {
        QFETCH(bool, stopped);
        QFETCH(QString, code);
        QTemporaryDir root, usb;
        Site site;   // serves nothing: offline
        Start s(root);
        connectTo(s, site);
        if (stopped) s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", update::kMaxDiscards));
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        QCOMPARE(s.c->status().errorCode, code.toStdString());
        const UpdateLedger ledger = s.c->ledger();
        s.c->stageFromUsb(package(usb, QStringLiteral("swapped.mup"), QStringLiteral("3.0.0")), QStringLiteral("2.0.0"));
        s.settle();
        QCOMPARE(s.ends.size(), size_t(1));
        QCOMPARE(s.ends[0].code, std::string(update::errors::kNotConfirmed));
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        QCOMPARE(s.c->status().errorCode, code.toStdString());
        QVERIFY(s.c->ledger() == ledger);
    }

    // ---- D12: what the settings say after «تثبيت التحديث الآن» ----

    /// The line must be true: "within a minute after the settings are closed" only when nothing else is in the way, "after the prayer" whenever
    /// a prayer window or the tracker is, and neither where no launcher installs anything. Once nothing holds it, the next minute installs it.
    /// On c9e4346 the status has no such answer, installNow() says nothing (no changed()), and the row keeps its button.
    void installNowSaysWhatItWaitsFor_data() {
        using W = settings::UpdateStatus::Wait;
        QTest::addColumn<bool>("launcher");
        QTest::addColumn<bool>("nearPrayer");
        QTest::addColumn<bool>("tracker");
        QTest::addColumn<bool>("slideshow");
        QTest::addColumn<int>("wait");
        QTest::newRow("the settings only") << true << false << false << false << int(W::CloseSettings);
        QTest::newRow("near a prayer") << true << true << false << false << int(W::AfterPrayer);
        QTest::newRow("the tracker") << true << false << true << false << int(W::AfterPrayer);
        QTest::newRow("near a prayer, and a slideshow") << true << true << false << true << int(W::AfterPrayer);
        QTest::newRow("a slideshow") << true << false << false << true << int(W::None);
        QTest::newRow("no launcher") << false << false << false << false << int(W::NotHere);   // ruling 725 (before: None)
        QTest::newRow("no launcher, near a prayer") << false << true << false << false << int(W::NotHere);
    }
    void installNowSaysWhatItWaitsFor() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(bool, launcher);
        QFETCH(bool, nearPrayer);
        QFETCH(bool, tracker);
        QFETCH(bool, slideshow);
        QFETCH(int, wait);
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.hour = 14;
        s.holder = QStringLiteral("settings");
        s.launcher = launcher;
        s.idle.tracker = tracker;
        s.idle.slideshow = slideshow;
        if (nearPrayer) s.prayers = {s.wallNow()};
        s.make().start();
        s.settle();
        const int before = launcher ? int(W::None) : int(W::NotHere);   // ruling 725: without the launcher it says so before anything is asked
        QCOMPARE(int(s.c->status().wait), before);   // not asked for yet
        int changes = 0;
        QObject::connect(s.c.get(), &settings::UpdateBackend::changed, s.c.get(), [&changes] { ++changes; });
        s.c->installNow();
        QCOMPARE(int(s.c->status().wait), wait);
        QCOMPARE(changes, wait == before ? 0 : 1);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        s.c->tick();
        QCOMPARE(int(s.c->status().wait), wait);
        QCOMPARE(changes, wait == before ? 0 : 1);   // the same answer is not news
        QVERIFY(s.exits.empty());
        s.launcher = true;
        s.holder.clear();
        s.idle.tracker = s.idle.slideshow = false;
        s.prayers.clear();
        s.c->tick();
        if (!launcher) {   // ruling 862: the press without the launcher took no request; under it, one press does
            QVERIFY(s.exits.empty());
            s.c->installNow();
        }
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// The settings stay open while a prayer comes and goes: the line follows within a minute, each way. On c9e4346: no line.
    void theWaitFollowsThePrayer() {
        using W = settings::UpdateStatus::Wait;
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.hour = 14;
        s.holder = QStringLiteral("settings");
        s.make().start();
        s.c->installNow();
        for (const bool prayer : {false, true, false}) {
            s.prayers = prayer ? std::vector<common::UtcMs>{s.wallNow()} : std::vector<common::UtcMs>();
            s.c->tick();
            QCOMPARE(int(s.c->status().wait), int(prayer ? W::AfterPrayer : W::CloseSettings));
        }
        QVERIFY(s.exits.empty());
    }

    // ---- Rulings 669, 673: the finished download is used again, and goes when its version is installed ----

    /// On c9e4346 every row asks for the package; the last two are guards. Whatever was there, the update is staged from the feed's bytes.
    void aFinishedDownloadIsUsed_data() {
        QTest::addColumn<int>("damage");
        QTest::addColumn<int>("downloads");
        QTest::newRow("the feed's file") << 0 << 0;
        QTest::newRow("one byte short") << 1 << 1;
        QTest::newRow("the right size, another hash") << 2 << 1;
    }
    void aFinishedDownloadIsUsed() {
        QFETCH(int, damage);
        QFETCH(int, downloads);
        QTemporaryDir root, web;
        Site site;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"));
        offer(site, QStringLiteral("2.0.0"), full);
        const QByteArray bytes = update::test::readAll(full);
        QByteArray there = bytes;
        if (damage == 1) there.chop(1);
        if (damage == 2) there[there.size() / 2] = static_cast<char>(there[there.size() / 2] ^ 1);
        const QString finished = root.filePath(QStringLiteral("update/downloads/2.0.0-full.mup"));
        write(finished, there);
        Start s(root);
        connectTo(s, site);
        s.make().start();
        s.settle();
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), downloads);
        QCOMPARE(update::test::readAll(finished), bytes);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
        QCOMPARE(update::test::readAll(root.filePath(QStringLiteral("update/staging/files/mithnah.exe"))), QByteArray("mithnah.exe 2.0.0"));
    }
    /// A finished file that cannot be staged is fetched anew, once (here the feed's own file is refused each time: signed by another key). A guard for
    /// the reuse: red if the file were tried again without end, or never fetched anew.
    void aFinishedDownloadThatCannotBeStagedIsFetchedOnce() {
        QTemporaryDir root, web;
        Site site;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"), QString(), update::test::testSeed("test-key-b"));
        offer(site, QStringLiteral("2.0.0"), full);
        write(root.filePath(QStringLiteral("update/downloads/2.0.0-full.mup")), update::test::readAll(full));
        Start s(root);
        connectTo(s, site);
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 1);
        QVERIFY(!s.c->staged());
        QCOMPARE(s.c->status().errorCode, std::string(update::errors::kBadSignature));
    }
    /// Ruling 688: when only the disk refuses, the finished file stays and nothing is fetched; the settings show the disk's error. The next check
    /// with a writable disk stages that file.
    /// On bdbd098: the file is deleted and fetched again, over a connection the mosque may pay for.
    void aFullDiskDoesNotCostTheDownload() {
        QTemporaryDir root, web;
        Site site;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"));
        offer(site, QStringLiteral("2.0.0"), full);
        const QString finished = root.filePath(QStringLiteral("update/downloads/2.0.0-full.mup"));
        write(finished, update::test::readAll(full));
        BadDisk disk;
        disk.failures = 100;
        Start s(root);
        connectTo(s, site);
        s.ops = &disk;
        s.make().start();
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 0);
        QCOMPARE(update::test::readAll(finished), update::test::readAll(full));
        QVERIFY(!s.c->staged());
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        QCOMPARE(s.c->status().errorCode, std::string(update::errors::kIo));
        disk.failures = 0;
        s.c->checkNow();
        s.settle();
        QCOMPARE(site.checks(), 2);
        QCOMPARE(site.asked.count(QStringLiteral("https://example.invalid/full.mup")), 0);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
    }
    /// When the launcher has confirmed the installed version, the packages up to it go; a newer one, the copy of the prepared update, an
    /// unfinished download and files that are not ours stay. Without that confirmation (a trial may be running) nothing goes.
    /// On c9e4346 the two packages stay for good, and the copy of the prepared update is deleted.
    void onlyInstalledPackagesAreTidiedAway_data() {
        QTest::addColumn<QByteArray>("lastResult");
        QTest::addColumn<bool>("tidied");
        QTest::newRow("confirmed") << result("confirmed", "1.0.0", "-") << true;
        QTest::newRow("no word from the launcher") << QByteArray() << false;
        QTest::newRow("another version was confirmed") << result("confirmed", "0.9.0", "-") << false;
        QTest::newRow("rolled back to this one") << result("rolled-back", "2.0.0", "trial.failed") << false;
    }
    void onlyInstalledPackagesAreTidiedAway() {
        QFETCH(QByteArray, lastResult);
        QFETCH(bool, tidied);
        QTemporaryDir root;
        Start s(root);
        s.autoOn = false;
        s.stage("2.0.0");
        const QStringList gone{QStringLiteral("0.9.0-full.mup"), QStringLiteral("1.0.0-delta.mup")};
        const QStringList kept{QStringLiteral("2.0.0-full.mup"), QStringLiteral("staged.mup"), QStringLiteral("0.9.0-full.mup.part"),
                               QStringLiteral("my-0.9.0-full.mup"), QStringLiteral("0.9.0-full.mup.bak"), QStringLiteral("0.9-full.mup")};
        for (const QString& name : gone + kept) write(root.filePath(QStringLiteral("update/downloads/") + name), "x");
        if (!lastResult.isEmpty()) s.lastResult(lastResult);
        s.make().start();
        s.settle();
        for (const QString& name : gone) QVERIFY2(QFile::exists(root.filePath(QStringLiteral("update/downloads/") + name)) != tidied, qPrintable(name));
        for (const QString& name : kept) QVERIFY2(QFile::exists(root.filePath(QStringLiteral("update/downloads/") + name)), qPrintable(name));
    }
    /// The launcher's "confirmed" is read at a start where the next update is already prepared: the settings say "ready", with its version, and the
    /// button that belongs to it installs it, also with automatic updates off (nothing looks online then, so nothing would correct the line).
    /// On 13fe870: "up to date", and no button.
    void aPreparedUpdateIsShownAfterAConfirmation_data() {
        QTest::addColumn<bool>("prepared");
        QTest::newRow("a newer update is prepared") << true;
        QTest::newRow("nothing is prepared") << false;   // a guard
    }
    void aPreparedUpdateIsShownAfterAConfirmation() {
        QFETCH(bool, prepared);
        QTemporaryDir root;
        Start s(root);
        s.autoOn = false;
        s.hour = 14;
        if (prepared) s.stage("2.0.0");
        s.lastResult(result("confirmed", "1.0.0", "-"));
        s.make().start();
        s.settle();
        QCOMPARE(s.c->status().phase, prepared ? settings::UpdateStatus::Phase::Ready : settings::UpdateStatus::Phase::UpToDate);
        QCOMPARE(s.c->status().version, prepared ? QStringLiteral("2.0.0") : QString());
        s.c->tick();
        QVERIFY(s.exits.empty());
        if (!prepared) return;
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    // ---- R9 (rulings 567, 641): nothing goes by itself while the clock is held ----

    /// "Check now" prepares the update; under an unset clock it is not a request to install it, because no prayer time would hold it back, nor while a
    /// restart would lose the time shown (review N2: nobody has told him so). The install button is. With a good clock "check now" still installs at the next quiet moment, as before (a guard).
    /// Before the change: the tick exits with 75 under the unset clock too; on d03e282: where the restart would lose the time.
    void checkNowUnderAnUnsetClockDoesNotInstall_data() {
        QTest::addColumn<int>("clock");
        QTest::newRow("unset") << int(update::ClockHold::Unset);
        QTest::newRow("lost at a restart") << int(update::ClockHold::LostAtRestart);
        QTest::newRow("a good clock") << int(update::ClockHold::None);
    }
    void checkNowUnderAnUnsetClockDoesNotInstall() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(int, clock);
        const update::ClockHold hold = update::ClockHold(clock);
        const bool held = hold != update::ClockHold::None;
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        s.autoOn = false;
        s.hour = 14;
        s.timeTrusted = hold != update::ClockHold::Unset;
        s.hold = hold;
        s.make().start();
        s.c->checkNow();
        s.settle();
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        // and the settings say so: it does not go by itself
        QCOMPARE(int(s.c->status().wait), int(hold == update::ClockHold::Unset ? W::ClockUnset : held ? W::ClockLostAtRestart : W::None));
        s.c->tick();
        QCOMPARE(s.exits.empty(), held);
        if (!held) return;
        QVERIFY(!s.armed());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// The settings name the clock for as long as it holds a prepared update that nobody has asked for; it follows within a minute. Once asked for, it is
    /// on its way, and only what that waits for is said. Without a launcher nothing can be installed here, so nothing is promised.
    /// Before the change: no such answer, and the line promises "a quiet moment".
    void theStatusNamesTheClock() {
        using W = settings::UpdateStatus::Wait;
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.hour = 14;
        s.hold = update::ClockHold::Unset;
        s.make().start();
        const auto wait = [&] { return int(s.c->status().wait); };
        QCOMPARE(wait(), int(W::ClockUnset));
        int told = 0;
        QObject::connect(s.c.get(), &settings::UpdateBackend::changed, s.c.get(), [&] { ++told; });
        s.hold = update::ClockHold::LostAtRestart;
        s.c->tick();
        s.c->tick();
        QCOMPARE(wait(), int(W::ClockLostAtRestart));
        QCOMPARE(told, 1);
        s.hold = update::ClockHold::None;
        s.c->tick();
        QCOMPARE(wait(), int(W::None));
        s.hold = update::ClockHold::Unset;
        s.launcher = false;
        s.c->tick();
        QCOMPARE(wait(), int(W::NotHere));   // ruling 725: it says it cannot install here (before: None)
        s.launcher = true;
        s.holder = QStringLiteral("settings");
        s.c->tick();
        QCOMPARE(wait(), int(W::ClockUnset));
        s.c->installNow();
        QCOMPARE(wait(), int(W::CloseSettings));
        QVERIFY(s.exits.empty());
        s.holder.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 700: a request made five minutes before the prayer was promised to wait for it. The clock falls before the build, where no prayer is known:
    /// the request ends, for the install button, "check now" and the «نعم» to a stick alike, and the settings name the clock and offer the button again.
    /// The clock coming back does not revive it: the person asks again, or the automatic rules install it at night.
    /// Before the change: the first tick under the unset clock exits with 75, minutes before the adhan.
    void aRequestEndsWhenTheClockIsLost_data() {
        QTest::addColumn<QString>("by");
        QTest::addColumn<QString>("then");
        QTest::newRow("install now, asked again") << QStringLiteral("install") << QStringLiteral("asked");
        QTest::newRow("install now, then the night") << QStringLiteral("install") << QStringLiteral("night");
        QTest::newRow("check now") << QStringLiteral("check") << QStringLiteral("asked");
        QTest::newRow("a stick") << QStringLiteral("stick") << QStringLiteral("asked");
        QTest::newRow("a stick, and the clock goes while it is checked") << QStringLiteral("stick, slow") << QStringLiteral("asked");
    }
    void aRequestEndsWhenTheClockIsLost() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(QString, by);
        QFETCH(QString, then);
        QTemporaryDir root, web, logs;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"));
        Site site;
        offer(site, QStringLiteral("2.0.0"), full);
        Start s(root);
        connectTo(s, site);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        std::function<void()> held;
        if (by == QLatin1String("stick, slow")) s.runAsync = [&held](std::function<void()> work) { held = std::move(work); };
        s.hour = 14;
        s.autoOn = then == QLatin1String("night");
        if (by == QLatin1String("install")) s.stage("2.0.0");
        const std::vector<common::UtcMs> soon{common::plusMs(s.wallNow(), 5 * 60000)};
        s.prayers = soon;
        s.make().start();
        s.settle();
        if (by == QLatin1String("install")) s.c->installNow();
        else if (by == QLatin1String("check")) s.c->checkNow();
        else s.c->stageFromUsb(full, QStringLiteral("2.0.0"), update::ClockHold::None);
        s.settle();
        const auto fall = [&] {
            s.hold = update::ClockHold::Unset;
            s.prayers.clear();   // as Integration gives them
            s.timeTrusted = false;
        };
        if (held) {
            fall();
            held();
            s.settle();
        } else {
            s.c->tick();
            QVERIFY(s.exits.empty());
            QCOMPARE(int(s.c->status().wait), int(W::AfterPrayer));
            fall();
        }
        s.c->tick();
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        QCOMPARE(int(s.c->status().wait), int(W::ClockUnset));
        QCOMPARE(logLines(logs.path(), "operator request dropped 2.0.0: clock_unset").size(), 1);
        s.hold = update::ClockHold::None;   // the clock is set: between the prayers of the same afternoon
        s.timeTrusted = true;
        s.c->tick();
        QVERIFY(s.exits.empty());
        QCOMPARE(int(s.c->status().wait), int(s.autoOn ? W::None : W::AutoOff));
        if (then == QLatin1String("night")) {
            s.hour = 2;
            s.c->tick();
        } else {
            s.c->installNow();
        }
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        s.c.reset();
    }
    /// Ruling 703: the clock is lost, and within the minute before the settings say so somebody presses "install now": the press shows the line and asks
    /// for nothing. The next one, under the line, counts. The same when an earlier request, promised the quiet moment, still waits.
    /// Before the change: the first press exits with 75, at an hour nobody was asked to judge.
    void aPressCountsForWhatTheScreenShowed_data() {
        QTest::addColumn<bool>("askedBefore");
        QTest::newRow("the first press") << false;
        QTest::newRow("an earlier request waits") << true;
    }
    void aPressCountsForWhatTheScreenShowed() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(bool, askedBefore);
        QTemporaryDir root;
        Start s(root);
        s.autoOn = false;
        s.hour = 14;
        s.stage("2.0.0");
        s.make().start();
        if (askedBefore) {
            s.holder = QStringLiteral("slideshow");
            s.c->installNow();
        }
        QCOMPARE(int(s.c->status().wait), int(askedBefore ? W::None : W::AutoOff));
        s.hold = update::ClockHold::Unset;   // and no tick yet
        s.timeTrusted = false;
        s.holder.clear();
        s.c->installNow();
        QCOMPARE(int(s.c->status().wait), int(W::ClockUnset));
        QVERIFY(s.exits.empty());
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 750, the same rule for every reason of the clock: pressed before the line changed, the button refreshes it and asks for nothing; the next
    /// press counts. A press under a line that still warns, after the clock was put right, is the same.
    /// On 5dc2b6e: the first press exits with 75.
    void aPressUnderAnotherReasonOnlyRefreshesTheLine_data() {
        QTest::addColumn<int>("shown");
        QTest::addColumn<int>("now");
        const int none = int(update::ClockHold::None), unset = int(update::ClockHold::Unset), lost = int(update::ClockHold::LostAtRestart);
        QTest::newRow("a phone's time confirmed over a dead battery") << none << lost;
        QTest::newRow("the same, from the unset line") << unset << lost;
        QTest::newRow("Windows put right, the line warns of the restart") << lost << none;
        QTest::newRow("Windows put right, the line says unset") << unset << none;
    }
    void aPressUnderAnotherReasonOnlyRefreshesTheLine() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(int, shown);
        QFETCH(int, now);
        const auto line = [](int hold) {
            return int(hold == int(update::ClockHold::Unset) ? W::ClockUnset : hold == int(update::ClockHold::LostAtRestart) ? W::ClockLostAtRestart : W::None);
        };
        QTemporaryDir root;
        Start s(root);
        s.hour = 14;
        s.stage("2.0.0");
        s.hold = update::ClockHold(shown);
        s.make().start();
        QCOMPARE(int(s.c->status().wait), line(shown));
        s.hold = update::ClockHold(now);   // and no look yet
        s.c->installNow();
        QVERIFY(s.exits.empty());
        QCOMPARE(int(s.c->status().wait), line(now));
        s.c->tick();
        QVERIFY(s.exits.empty());   // no request stands
        QVERIFY(!s.armed());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// A request made under the unset clock, by somebody who read that the app does not know the prayer times, stands (ruling 641). A guard for ruling 700.
    void aRequestUnderAnUnsetClockStands_data() {
        QTest::addColumn<bool>("stick");
        QTest::newRow("install now") << false;
        QTest::newRow("a stick") << true;
    }
    void aRequestUnderAnUnsetClockStands() {
        QFETCH(bool, stick);
        QTemporaryDir root, usb;
        Start s(root);
        s.trusted = update::test::trustA();
        s.autoOn = false;
        s.hour = 14;
        s.hold = update::ClockHold::Unset;
        s.timeTrusted = false;
        if (!stick) s.stage("2.0.0");
        s.holder = QStringLiteral("settings");
        s.make().start();
        if (stick) s.c->stageFromUsb(package(usb, QStringLiteral("a.mup"), QStringLiteral("2.0.0")), QStringLiteral("2.0.0"), update::ClockHold::Unset);
        else s.c->installNow();
        s.settle();
        s.c->tick();
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.holder.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 751, the one rule of 700 and 750 as well: a request is valid for the hold that was on the screen when it was made, and for no worse one.
    /// Where it ends the settings give the clock's reason again, although somebody had asked, and the next press counts.
    /// On 2d8129b: in every row that ends "then lost at a restart" the request goes on and exits with 75; "then unset" ends only at the next minute.
    /// The rows that stand are guards.
    void aRequestIsValidForTheHoldItWasMadeUnder_data() {
        QTest::addColumn<int>("told");
        QTest::addColumn<int>("now");
        QTest::addColumn<bool>("stick");
        QTest::addColumn<bool>("stands");
        const int none = int(update::ClockHold::None), unset = int(update::ClockHold::Unset), lost = int(update::ClockHold::LostAtRestart);
        QTest::newRow("unset, then lost at a restart") << unset << lost << false << false;
        QTest::newRow("nothing, then lost at a restart") << none << lost << false << false;
        QTest::newRow("lost at a restart, then unset") << lost << unset << false << false;
        QTest::newRow("lost at a restart, as he was told") << lost << lost << false << true;
        QTest::newRow("lost at a restart, then Windows is put right") << lost << none << false << true;
        QTest::newRow("unset, then Windows is put right") << unset << none << false << true;
        QTest::newRow("a stick: nothing, then lost at a restart") << none << lost << true << false;
        QTest::newRow("a stick: unset, then lost at a restart") << unset << lost << true << false;
        QTest::newRow("a stick: lost at a restart, as he was told") << lost << lost << true << true;
    }
    void aRequestIsValidForTheHoldItWasMadeUnder() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(int, told);
        QFETCH(int, now);
        QFETCH(bool, stick);
        QFETCH(bool, stands);
        QTemporaryDir root, usb, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.trusted = update::test::trustA();
        s.hour = 14;
        s.holder = QStringLiteral("slideshow");   // the request waits
        s.hold = update::ClockHold(told);
        if (!stick) s.stage("2.0.0");
        s.make().start();
        if (stick) {
            const QString path = package(usb, QStringLiteral("a.mup"), QStringLiteral("2.0.0"));
            s.hold = update::ClockHold(now);   // it changes while the package is prepared
            s.c->stageFromUsb(path, QStringLiteral("2.0.0"), update::ClockHold(told));
            s.settle();
        } else {
            s.c->installNow();
            QCOMPARE(int(s.c->status().wait), int(W::None));   // asked for: no reason of the clock
            s.hold = update::ClockHold(now);
            s.c->timeChanged();   // the wall's look, before the minute
        }
        QVERIFY(s.c->staged());
        const W reason = now == int(update::ClockHold::Unset) ? W::ClockUnset : W::ClockLostAtRestart;
        QCOMPARE(int(s.c->status().wait), int(stands ? W::None : reason));
        QCOMPARE(logLines(logs.path(), "operator request dropped 2.0.0").size(), stands ? 0 : 1);
        s.holder.clear();
        s.c->tick();
        if (!stands) {
            QVERIFY(s.exits.empty());
            QVERIFY(!s.armed());
            s.c->installNow();   // under the line
        }
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        s.c.reset();
    }
    /// Ruling 716: with automatic updates off a prepared update never goes by itself, and the status says so until somebody asks for it. The clock's
    /// two reasons come first (ruling 724), and the switch is followed at once, not at the next minute.
    /// On 626bbfa: None throughout, where the settings promise "a quiet moment".
    void theStatusSaysThatAutomaticUpdatesAreOff() {
        using W = settings::UpdateStatus::Wait;
        QTemporaryDir root;
        Start s(root);
        s.autoOn = false;
        s.stage("2.0.0");
        s.make().start();
        const auto wait = [&] { return int(s.c->status().wait); };
        QCOMPARE(wait(), int(W::AutoOff));
        s.c->tick();
        QVERIFY(s.exits.empty());   // 02:30, and it does not go
        int told = 0;
        QObject::connect(s.c.get(), &settings::UpdateBackend::changed, s.c.get(), [&] { ++told; });
        s.autoOn = true;
        s.c->autoEnabledChanged();
        QCOMPARE(wait(), int(W::None));
        s.autoOn = false;
        s.c->autoEnabledChanged();
        s.c->autoEnabledChanged();
        QCOMPARE(wait(), int(W::AutoOff));
        QCOMPARE(told, 2);
        s.hold = update::ClockHold::Unset;
        s.c->tick();
        QCOMPARE(wait(), int(W::ClockUnset));
        s.hold = update::ClockHold::LostAtRestart;   // ruling 724: installing loses the time shown, which he must know before he presses
        s.c->tick();
        QCOMPARE(wait(), int(W::ClockLostAtRestart));
        s.autoOn = true;    // the switch changes nothing while the clock's reason stands
        s.c->autoEnabledChanged();
        QCOMPARE(wait(), int(W::ClockLostAtRestart));
        s.autoOn = false;
        s.c->autoEnabledChanged();
        QCOMPARE(wait(), int(W::ClockLostAtRestart));
        s.hold = update::ClockHold::None;
        s.c->tick();
        QCOMPARE(wait(), int(W::AutoOff));
        s.launcher = false;   // nothing can be installed here: ruling 725 says so and offers no button (before: None)
        s.c->tick();
        QCOMPARE(wait(), int(W::NotHere));
        s.launcher = true;
        s.holder = QStringLiteral("slideshow");
        s.c->installNow();    // asked for: as before
        QCOMPARE(wait(), int(W::None));
        s.holder = QStringLiteral("settings");
        s.c->tick();
        QCOMPARE(wait(), int(W::CloseSettings));
        s.holder.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 729: the app was started with automatic updates off. Switched on, it looks online once, as the start would have, and the settings' line
    /// changes; off and on again looks no second time.
    /// On 0dec3a8: no check, and the line goes on saying "not checked yet" until the next start.
    void switchingAutomaticUpdatesOnChecksOnce() {
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        Start s(root);
        connectTo(s, site);
        s.autoOn = false;
        s.hour = 14;
        s.make().start();
        s.settle();
        s.c->autoEnabledChanged();   // still off
        s.settle();
        QCOMPARE(site.checks(), 0);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Idle);
        s.autoOn = true;
        s.c->autoEnabledChanged();
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(s.c->status().version, QStringLiteral("2.0.0"));
        s.c->tick();
        s.settle();
        QCOMPARE(site.checks(), 1);   // ruling 731: the immediate step and the next minute do not both check
        QVERIFY(s.exits.empty());   // not the operator's request to install: it waits for the night
        for (const bool on : {false, true}) {
            s.uptime += 3600000;
            s.autoOn = on;
            s.c->autoEnabledChanged();
            s.c->tick();
            s.settle();
        }
        QCOMPARE(site.checks(), 1);
    }
    /// Switched on while a check or a staging is running: nothing new starts beside it. Ruling 731: after the stick's preparation the next minute makes
    /// the one check that is still owed; after a check nothing is owed.
    /// On aff50e0: the stick's row looks online only after the next start. The check's row is a guard.
    void switchingOnStartsNothingBesideRunningWork_data() {
        QTest::addColumn<bool>("stick");
        QTest::newRow("a check") << false;
        QTest::newRow("a stick being prepared") << true;
    }
    void switchingOnStartsNothingBesideRunningWork() {
        QFETCH(bool, stick);
        QTemporaryDir root, web;
        Site site;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"));
        offer(site, QStringLiteral("2.0.0"), full);
        Start s(root);
        connectTo(s, site);
        s.autoOn = false;
        s.hour = 14;
        s.holder = QStringLiteral("settings");   // where the switch is: nothing is installed meanwhile
        std::vector<std::function<void()>> works;
        s.runAsync = [&works](std::function<void()> work) { works.push_back(std::move(work)); };
        s.make().start();
        QCOMPARE(works.size(), size_t(0));
        if (stick) s.c->stageFromUsb(full, QStringLiteral("2.0.0"));
        else s.c->checkNow();
        QCOMPARE(works.size(), size_t(1));
        s.autoOn = true;
        s.c->autoEnabledChanged();
        QCOMPARE(works.size(), size_t(1));
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Checking);
        works[0]();
        s.settle();
        QCOMPARE(works.size(), size_t(1));
        QCOMPARE(site.checks(), stick ? 0 : 1);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        s.c->tick();
        QCOMPARE(works.size(), size_t(stick ? 2 : 1));
        if (stick) works[1]();
        s.settle();
        QCOMPARE(site.checks(), 1);
        for (int n = 0; n < 3; ++n) s.c->tick();
        QCOMPARE(works.size(), size_t(stick ? 2 : 1));
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        QVERIFY(s.exits.empty());
    }
    /// Ruling 731 (review N1): the launcher threw the prepared update away, and the start stages it again from the kept copy. The start's check, skipped
    /// because that was running, is made by the next minute, once. The same version again is not a new one: what was counted against it stays.
    /// On aff50e0: no check until the next start.
    void theCheckSkippedByStagingAgainFollowsOnce() {
        QTemporaryDir root, web;
        Site site;
        const QString full = package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0"));
        offer(site, QStringLiteral("2.0.0"), full);
        write(root.filePath(QStringLiteral("update/downloads/staged.mup")), update::test::readAll(full));
        Start s(root);
        connectTo(s, site);
        s.hour = 14;
        s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", 1));
        s.make().start();
        s.settle();
        QVERIFY(s.c->staged());   // from the kept copy
        QCOMPARE(site.checks(), 0);
        QCOMPARE(s.c->ledger().discards, 1);
        s.c->tick();
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(s.c->ledger().discards, 1);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Ready);
        for (int n = 0; n < 3; ++n) {
            s.c->tick();
            s.settle();
        }
        QCOMPARE(site.checks(), 1);
        QCOMPARE(s.c->ledger().discards, 1);
        QVERIFY(s.exits.empty());
    }
    /// Ruling 731: without a network a try that fails counts for the day, at the start and by the switch alike: never one try a minute.
    /// Red if checkIfDue() looked at the last check that worked, or if check() noted the time only at its end.
    void aFailedCheckIsNotTriedEveryMinute_data() {
        QTest::addColumn<bool>("onAtTheStart");
        QTest::newRow("at the start") << true;
        QTest::newRow("by the switch") << false;
    }
    void aFailedCheckIsNotTriedEveryMinute() {
        QFETCH(bool, onAtTheStart);
        QTemporaryDir root;
        Site site;   // serves nothing: offline
        Start s(root);
        connectTo(s, site);
        s.autoOn = onAtTheStart;
        s.hour = 14;
        s.make().start();
        s.settle();
        s.autoOn = true;
        s.c->autoEnabledChanged();
        s.settle();
        QCOMPARE(site.checks(), 1);
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        for (s.uptime = 60000; s.uptime < UpdateController::kCheckEveryMs; s.uptime += 60000) {
            s.c->tick();
            if (s.uptime % 3600000 == 0) s.settle();
        }
        s.settle();
        QCOMPARE(site.checks(), 1);
        s.c->tick();   // a day after it
        s.settle();
        QCOMPARE(site.checks(), 2);
    }
    /// Support reads in the log why a wall neither updates nor restarts: one line for each of the two, not one a minute, and a new one when the
    /// reason changes. Once the clock is right the update goes.
    /// Before the change: no such line, and the first tick exits with 75.
    void theClockHoldIsLoggedOnce() {
        QTemporaryDir root, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        s.uptime = UpdateController::kWeeklyRestartMs;
        const auto lines = [&](const char* needle) { return logLines(logs.path(), needle).size(); };
        s.hold = update::ClockHold::Unset;
        for (int i = 0; i < 5; ++i) s.c->tick();
        QCOMPARE(lines("waiting 2.0.0 (scheduled): clock_unset"), 1);
        QCOMPARE(lines("weekly restart waiting: clock_unset"), 1);
        s.hold = update::ClockHold::LostAtRestart;
        for (int i = 0; i < 5; ++i) s.c->tick();
        QCOMPARE(lines("waiting 2.0.0 (scheduled): clock_lost_at_restart"), 1);
        QCOMPARE(lines("weekly restart waiting: clock_lost_at_restart"), 1);
        QCOMPARE(lines("waiting"), 4);
        QVERIFY(s.exits.empty());
        s.hold = update::ClockHold::None;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
        s.c.reset();
    }

    // ---- D8 (ruling 569): the last update leaves one notice for a day of running time ----

    /// The first start of a newer version announces it, once, whether the launcher's "confirmed" is there already, comes only with the next start
    /// (the usual order), or never. Before the change: nothing says that the wall was updated.
    void anUpdateIsAnnouncedOnce_data() {
        QTest::addColumn<int>("confirmedAtStart");
        QTest::newRow("confirmed is there at once") << 0;
        QTest::newRow("confirmed comes with the next start") << 1;
        QTest::newRow("confirmed never comes") << 2;
    }
    void anUpdateIsAnnouncedOnce() {
        QFETCH(int, confirmedAtStart);
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("1.0.0");
        ledgerOnDisk(root, before);
        for (int n = 0; n < 3; ++n) {
            Start s(root);
            s.installed = Version{1, 1, 0};
            if (n == confirmedAtStart && n < 2) s.lastResult(result("confirmed", "1.1.0", "-"));
            s.make().start();
            QCOMPARE(int(s.c->notice()), int(n < 2 ? UpdateNotice::Updated : UpdateNotice::None));   // a restart during the day keeps it
            QCOMPARE(s.c->ledger().lastVersion, QStringLiteral("1.1.0"));
            QVERIFY(s.c->ledger().failedVersion.isEmpty());
            if (n == 1) {   // the day is over; the third start must not begin another
                for (s.uptime = 0; s.uptime <= 25 * kHour; s.uptime += 60000) s.c->tick();   // a look a minute: a longer gap between looks is not counted (ruling 815)
                QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
            }
        }
    }
    /// What is no update is not announced: a first install, which also writes no file; the same version again; an older one put back by an
    /// installer, which ends an "updated" too. A ledger without the version is of 1.0.2 or older, so this version is new here.
    /// Before the change: no notice in any row; the rows without one are guards.
    void onlyANewerVersionIsAnnounced_data() {
        QTest::addColumn<bool>("ledger");
        QTest::addColumn<QString>("last");
        QTest::addColumn<bool>("announced");
        QTest::newRow("first install") << false << QString() << false;
        QTest::newRow("a ledger of 1.0.2") << true << QString() << true;
        QTest::newRow("an older version ran") << true << QStringLiteral("0.9.0") << true;
        QTest::newRow("the same version") << true << QStringLiteral("1.0.0") << false;
        QTest::newRow("a newer version ran") << true << QStringLiteral("1.0.1") << false;
    }
    void onlyANewerVersionIsAnnounced() {
        QFETCH(bool, ledger);
        QFETCH(QString, last);
        QFETCH(bool, announced);
        QTemporaryDir root;
        if (ledger) {
            UpdateLedger l;
            l.lastVersion = last;
            if (last == QLatin1String("1.0.1")) {
                l.notice = UpdateNotice::Updated;
                l.noticeMinutes = 600;
            }
            ledgerOnDisk(root, l);
        }
        Start s(root);
        s.make().start();
        QCOMPARE(int(s.c->notice()), int(announced ? UpdateNotice::Updated : UpdateNotice::None));
        QCOMPARE(s.c->ledger().lastVersion, QStringLiteral("1.0.0"));
        QCOMPARE(QFile::exists(root.filePath(QStringLiteral("data/update-state.json"))), ledger);
    }
    /// After a rollback the wall says so in place of an older "updated", and the settings name the version, also after a check that finds nothing else
    /// than the barred version, and after a restart. When a newer version runs, that is over.
    /// Before the change: the settings say "up to date" on a wall whose update has just failed.
    void aRollbackIsNeverUpToDate() {
        using P = settings::UpdateStatus::Phase;
        QTemporaryDir root, web;
        Site site;
        offer(site, QStringLiteral("2.0.0"), package(web, QStringLiteral("full.mup"), QStringLiteral("2.0.0")));
        UpdateLedger before;   // as the launcher put it back
        before.lastVersion = QStringLiteral("1.0.0");
        before.notice = UpdateNotice::Updated;
        before.noticeMinutes = 30;
        ledgerOnDisk(root, before);
        write(root.filePath(QStringLiteral("update/bad-versions.txt")), "mithnah-bad-versions 1\n2.0.0\n");
        for (int n = 0; n < 2; ++n) {
            Start s(root);
            connectTo(s, site);
            if (n == 0) s.lastResult(result("rolled-back", "2.0.0", "trial.crash"));
            s.make().start();
            s.settle();
            QCOMPARE(site.checks(), n + 1);
            QCOMPARE(int(s.c->status().phase), int(P::UpToDate));   // nothing newer that may be installed
            QCOMPARE(s.c->status().failedVersion, QStringLiteral("2.0.0"));
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::RolledBack));
            QCOMPARE(s.c->ledger().noticeMinutes, kNoticeMinutes);
        }
        Start s(root);
        s.installed = Version{2, 0, 1};
        s.make().start();
        QVERIFY(s.c->status().failedVersion.isEmpty());
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
    }
    /// A last-result.txt left over from an earlier failure, while that version or a newer one runs: nothing is said and nothing changes but the file,
    /// which goes. On afeac02: the running version is named as failed here, and the wall would announce a rollback.
    void anOldRollbackSaysNothingAboutTheRunningVersion_data() {
        QTest::addColumn<int>("patch");
        QTest::newRow("that version runs") << 0;
        QTest::newRow("a newer one runs") << 1;
    }
    void anOldRollbackSaysNothingAboutTheRunningVersion() {
        QFETCH(int, patch);
        QTemporaryDir root;
        Start s(root);
        s.installed = Version{2, 0, patch};
        UpdateLedger before;
        before.lastVersion = QStringLiteral("2.0.%1").arg(patch);
        before.version = QStringLiteral("3.0.0");
        before.badDownloads = 1;
        ledgerOnDisk(root, before);
        s.lastResult(result("rolled-back", "2.0.0", "trial.crash"));
        s.make().start();
        QVERIFY(s.c->status().failedVersion.isEmpty());
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
        QVERIFY(s.c->ledger() == before);
        QVERIFY(!QFile::exists(s.updateDir() + QStringLiteral("/last-result.txt")));
    }
    /// The launcher's file could not be deleted and is read at every start: the notice does not start its day again.
    /// Before the change: no notice. With the version not compared: red at the second start.
    void aRollbackReadTwiceIsAnnouncedOnce() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("1.0.0");
        ledgerOnDisk(root, before);
        for (int n = 0; n < 2; ++n) {
            Start s(root);
            s.lastResult(result("rolled-back", "2.0.0", "trial.crash"));
            s.make().start();
            QCOMPARE(int(s.c->notice()), int(n == 0 ? UpdateNotice::RolledBack : UpdateNotice::None));
            for (s.uptime = 0; s.uptime <= 25 * kHour; s.uptime += 60000) s.c->tick();   // a look a minute: a longer gap is not counted (ruling 815)
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
        }
    }
    /// 24 hours of the app running, whatever the PC's clock does, and at most an hour more over a restart. The end is told, once.
    /// Before the change: no notice.
    void theNoticeEndsAfterADay() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        const std::int64_t minute = 60000;
        {
            Start s(root);
            s.autoOn = false;
            s.make().start();
            for (s.uptime = 0; s.uptime <= 10 * kHour + 59 * minute; s.uptime += minute) {
                if (s.uptime == 5 * kHour) s.clock.advanceMs(72 * kHour);
                if (s.uptime == 6 * kHour) s.clock.advanceMs(-200 * kHour);
                s.c->tick();
            }
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        }
        Start s(root);   // ten hours are saved, the 59 minutes after them are not
        s.autoOn = false;
        s.make().start();
        QCOMPARE(s.c->ledger().noticeMinutes, 14 * 60);
        int told = 0;
        QObject::connect(s.c.get(), &UpdateController::noticeChanged, s.c.get(), [&] { ++told; });
        for (s.uptime = 0; s.uptime < 14 * kHour; s.uptime += minute) s.c->tick();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        QCOMPARE(told, 0);
        s.uptime = 14 * kHour;   // the 840th minute of being drawn
        s.c->tick();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
        QCOMPARE(told, 1);
    }

    // ---- Ruling 815: the notice's day counts only the time in which the wall draws its row ----

    /// A day under a time warning (or under the settings, the slideshow): the note is not drawn, so nothing of its day goes and nothing is written for it. Then
    /// it is drawn, and it ends after a whole day of that, told once, in 24 writes. Before the change: the note was gone after the first 24 hours of running.
    void aDayUnderATimeWarningLeavesTheNoteDueInFull() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        BadDisk disk;
        disk.where = QStringLiteral("update-state.json");
        storage::DurableFiles counted(disk);
        bool drawn = false;   // a time warning has the row
        Start s(root);
        s.autoOn = false;
        s.ledgerFiles = &counted;
        s.noteDrawn = [&] { return drawn; };
        s.make().start();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        const std::int64_t minute = 60000;
        const int writtenAtStart = disk.replaced;
        for (s.uptime = 0; s.uptime <= 30 * kHour; s.uptime += minute) s.c->tick();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        QCOMPARE(s.c->ledger().noticeMinutes, kNoticeMinutes);
        QCOMPARE(disk.replaced, writtenAtStart);   // a row nobody saw costs no write
        int told = 0;
        QObject::connect(s.c.get(), &UpdateController::noticeChanged, s.c.get(), [&] { ++told; });
        drawn = true;   // the warning ended
        const std::int64_t from = s.uptime;
        for (int m = 0; m < 24 * 60; ++m) {   // the first look after it has no earlier one to count from: the last minute is counted at the 1440th
            s.uptime = from + m * minute;
            s.c->tick();
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        }
        QCOMPARE(told, 0);
        s.uptime = from + 24 * 60 * minute;
        s.c->tick();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
        QCOMPARE(told, 1);
        QCOMPARE(disk.replaced - writtenAtStart, 24);   // one write an hour of drawn time; the last one ends it
        const auto saved = parseLedger(update::test::readAll(root.filePath(QStringLiteral("data/update-state.json"))));
        QVERIFY(saved.has_value());
        QCOMPARE(int(saved->notice), int(UpdateNotice::None));
    }

    /// The row is drawn now and then (an overlay opens, a warning comes and goes): only those minutes count, and the end comes at the very minute that
    /// the rule says, not before. An interval counts when the row was drawn at both of its looks.
    void onlyTheDrawnMinutesCount() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        int look = 0;
        const auto drawnAt = [](int k) { return (k / 7) % 3 != 0 && (k / 50) % 2 == 0; };   // an irregular pattern: drawn about a third of the time
        Start s(root);
        s.autoOn = false;
        s.noteDrawn = [&] { return drawnAt(look); };
        s.make().start();
        int shown = 0, endedAt = -1;
        for (look = 0; look < 12000 && endedAt < 0; ++look) {
            s.uptime = look * 60000LL;
            if (look > 0 && drawnAt(look) && drawnAt(look - 1)) ++shown;
            s.c->tick();
            if (s.c->notice() == UpdateNotice::None) endedAt = look;
            else QVERIFY2(shown < kNoticeMinutes, "it must have ended");
        }
        QVERIFY(endedAt > 0);
        QCOMPARE(shown, kNoticeMinutes);   // it ended at the look at which the drawn minutes reached a day, and at no other
    }

    /// A PC that slept (or an app that stalled) between two looks has not shown the row: a look counts at most two minutes.
    void aGapBetweenLooksIsNotShownTime() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        Start s(root);
        s.autoOn = false;
        s.make().start();
        const std::int64_t minute = 60000;
        s.c->tick();
        s.uptime = 10 * kHour;   // slept
        s.c->tick();
        for (int m = 1; m < 1438; ++m) {   // 2 minutes were counted for the gap, then 1437 more are not yet a day
            s.uptime = 10 * kHour + m * minute;
            s.c->tick();
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        }
        s.uptime = 10 * kHour + 1438 * minute;
        s.c->tick();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
    }

    /// A restart in the middle: what was saved is kept (an hour of drawn time makes a write, and so does any other write of the ledger), what had not been
    /// is repeated, at most that hour; nothing is lost. What the restarted wall does not draw is not counted either.
    void aRestartNeitherLosesTheDayNorStartsItAgain() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        const std::int64_t minute = 60000;
        {
            Start s(root);
            s.autoOn = false;
            s.make().start();
            for (s.uptime = 0; s.uptime <= 330 * minute; s.uptime += minute) s.c->tick();   // 330 minutes drawn: five hours are saved, the half hour is not
        }
        bool drawn = false;
        Start s(root);
        s.autoOn = false;
        s.noteDrawn = [&] { return drawn; };
        s.make().start();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));   // not announced again, not ended
        QCOMPARE(s.c->ledger().noticeMinutes, kNoticeMinutes - 300);
        for (s.uptime = 0; s.uptime <= 10 * kHour; s.uptime += minute) s.c->tick();   // ten hours under a warning
        QCOMPARE(s.c->ledger().noticeMinutes, kNoticeMinutes - 300);
        drawn = true;
        const std::int64_t from = s.uptime;
        const int due = kNoticeMinutes - 300;
        for (int m = 0; m < due; ++m) {
            s.uptime = from + m * minute;
            s.c->tick();
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        }
        s.uptime = from + due * minute;
        s.c->tick();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
    }

    /// With no note nothing is saved by the looks: noticeMinutes is 0 then, and a threshold of 0 must not mean "save at every look". Not for a ledger that has
    /// no note, and not for a first install, which has no ledger and must not get one from a tick. Before the fix both were red (a write at every look).
    void aWallWithoutANoteWritesNothingAtItsLooks() {
        for (const bool firstInstall : {false, true}) {
            QTemporaryDir root;
            if (!firstInstall) {
                UpdateLedger l;
                l.lastVersion = QStringLiteral("1.0.0");   // the version that runs: nothing to announce
                ledgerOnDisk(root, l);
            }
            BadDisk disk;
            disk.where = QStringLiteral("update-state.json");
            storage::DurableFiles counted(disk);
            Start s(root);
            s.autoOn = false;
            s.ledgerFiles = &counted;
            s.make().start();
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
            const int writtenAtStart = disk.replaced;
            for (s.uptime = 0; s.uptime < 100 * 60000; s.uptime += 60000) s.c->tick();
            QCOMPARE(disk.replaced, writtenAtStart);
            if (firstInstall) QVERIFY(!QFile::exists(root.filePath(QStringLiteral("data/update-state.json"))));
        }
    }

    /// A PC used less than an hour a day never reaches the hourly save, so a clean quit saves what was shown, once: 50 minutes a day end the note on the
    /// 29th day of use (the last 40 minutes end it at a look), not never. A quit with no note, or with less than a minute unsaved, writes nothing.
    void aCleanQuitSavesTheShownTime() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        BadDisk disk;
        disk.where = QStringLiteral("update-state.json");
        storage::DurableFiles counted(disk);
        int sessions = 0;
        for (; sessions < 40; ++sessions) {
            Start s(root);
            s.autoOn = false;
            s.ledgerFiles = &counted;
            s.make().start();
            if (s.c->notice() == UpdateNotice::None) break;
            const int written = disk.replaced;
            for (s.uptime = 0; s.uptime <= 50 * 60000; s.uptime += 60000) s.c->tick();
            if (sessions == 28) {   // 40 minutes are left of the day: the look that reaches them saves, and ends it, with no quit
                QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
                continue;
            }
            QCOMPARE(disk.replaced, written);   // fifty minutes: no hourly write
            s.c->saveShownTime();
            QCOMPARE(disk.replaced, written + 1);
            s.c->saveShownTime();
            QCOMPARE(disk.replaced, written + 1);   // nothing more is unsaved
            QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        }
        QCOMPARE(sessions, 29);   // the 30th start finds it over
        const int written = disk.replaced;
        Start s(root);
        s.ledgerFiles = &counted;
        s.make().start();
        s.c->saveShownTime();
        QCOMPARE(disk.replaced, written);   // no note: a quit writes nothing
    }

    /// Rolled back to 1.0.2 (or to any build that reads eight keys): the ledger of this build, with a note in it, reads there as it did before the note
    /// existed, and so does one without a note. The new count is the key the note already had, so there is no new key at all. An older ledger of this
    /// build, which counted running minutes in the same key, reads here as it read: the same minutes, now drawn minutes.
    void aRolledBackWallReadsTheLedger() {
        UpdateLedger l;
        l.version = QStringLiteral("1.0.4");
        l.buildsCut = 2;
        l.discards = 1;
        l.badDownloads = 1;
        l.fullOnly = true;
        l.lastArmNight = 20444;
        l.stagedAtMs = 1796000000000LL;
        const UpdateLedger plain = l;
        l.lastVersion = QStringLiteral("1.0.3");
        l.failedVersion = QStringLiteral("1.0.4");
        l.notice = UpdateNotice::RolledBack;
        l.noticeMinutes = 777;
        for (const UpdateLedger& one : {plain, l}) {
            const auto old = read102(renderLedger(one));
            QVERIFY(old.has_value());
            QCOMPARE(old->version, plain.version);
            QCOMPARE(old->buildsCut, plain.buildsCut);
            QCOMPARE(old->discards, plain.discards);
            QCOMPARE(old->badDownloads, plain.badDownloads);
            QCOMPARE(old->fullOnly, plain.fullOnly);
            QCOMPARE(old->lastArmNight, plain.lastArmNight);
            QCOMPARE(old->stagedAtMs, plain.stagedAtMs);
        }
        // the ledger of this build before the change, as it stands on a disk (a note, 600 minutes of it left, no other key that is new)
        const QByteArray onDisk =
            "{\n \"format\": 1,\n \"version\": \"\",\n \"buildsCut\": 0,\n \"discards\": 0,\n \"badDownloads\": 0,\n \"fullOnly\": false,\n"
            " \"lastArmNight\": -1,\n \"stagedAtMs\": -1,\n \"lastVersion\": \"1.1.0\",\n \"failedVersion\": \"\",\n \"notice\": \"updated\",\n \"noticeMinutes\": 600\n}\n";
        const auto read = parseLedger(onDisk);
        QVERIFY(read.has_value());
        QCOMPARE(int(read->notice), int(UpdateNotice::Updated));
        QCOMPARE(read->noticeMinutes, 600);
        // the keys it writes are the keys it wrote, and the ones 1.0.4 adds (ruling 672: the stamp's version; row 56: the operator's request; ruling 855:
        // format 1 kept, keys only added)
        QStringList keys = QJsonDocument::fromJson(renderLedger(*read)).object().keys();
        keys.sort();
        QCOMPARE(keys, (QStringList{"badDownloads", "buildsCut", "discards", "failedVersion", "format", "fullOnly", "lastArmNight", "lastVersion", "notice",
                                    "noticeMinutes", "requestHold", "requestVersion", "stagedAtMs", "stagedVersion", "version"}));
        QVERIFY(read102(onDisk).has_value());
    }

    /// A notice that cannot be saved is not shown: on a full disk it would come back at every start. Once the ledger can be saved, it shows.
    /// Before the change: no notice. With the save not asked about: red at the first line.
    void aNoticeThatCannotBeSavedIsNotShown() {
        QTemporaryDir root;
        UpdateLedger before;
        before.lastVersion = QStringLiteral("0.9.0");
        ledgerOnDisk(root, before);
        BadDisk disk;
        disk.failures = 1000;
        disk.where = QStringLiteral("update-state.json");
        storage::DurableFiles onBadDisk(disk);
        Start s(root);
        s.ledgerFiles = &onBadDisk;
        s.make().start();
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::None));
        int told = 0;
        QObject::connect(s.c.get(), &UpdateController::noticeChanged, s.c.get(), [&] { ++told; });
        s.uptime = 30 * kHour;
        s.c->tick();
        disk.failures = 0;
        s.c->checkNow();   // saves
        QCOMPARE(int(s.c->notice()), int(UpdateNotice::Updated));
        QCOMPARE(s.c->ledger().noticeMinutes, kNoticeMinutes);
        QCOMPARE(told, 1);
    }
    /// A hand-edited or damaged ledger changes words at most: what is no version is not shown, a longer notice is cut to a day, an unknown kind is none.
    void theNoticeKeysAreRead() {
        UpdateLedger l;
        l.lastVersion = QStringLiteral("1.0.3");
        l.failedVersion = QStringLiteral("1.0.4");
        l.notice = UpdateNotice::RolledBack;
        l.noticeMinutes = 61;
        const QByteArray good = renderLedger(l);
        QVERIFY(parseLedger(good) && *parseLedger(good) == l);
        const auto with = [&](const char* from, const char* to) { return *parseLedger(QByteArray(good).replace(from, to)); };
        QCOMPARE(with("1.0.4", "call 555").failedVersion, QString());
        QCOMPARE(with("61", "999999").noticeMinutes, kNoticeMinutes);
        QCOMPARE(int(with("61", "-5").notice), int(UpdateNotice::None));
        QCOMPARE(int(with("rolled-back", "other").notice), int(UpdateNotice::None));
        QCOMPARE(with("rolled-back", "other").noticeMinutes, 0);
    }
};

QTEST_GUILESS_MAIN(TestIntUpdate)
#include "test_int_update.moc"
