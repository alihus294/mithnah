// The remote server over real sockets, against real core objects (README 3.3, 4, 7, 8; S15). One FakeWall per test; its clock is moved
// by hand, so nothing here waits for a real minute.
#include <QElapsedTimer>
#include <QtTest>

#include <cmath>
#include <utility>

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QWebSocket>

#ifdef Q_OS_LINUX
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "errors/catalogue.h"
#include "fake_wall.h"
#include "remote/server/address_watch.h"
#include "remote/server/protocol.h"
#include "remote/server/wire.h"
#include "storage/atomic_file.h"

using namespace mithnah;
using namespace mithnah::remote;
using testhost::FakeWall;

namespace {

constexpr int kWaitMs = 15000;   // a wait ends as soon as the thing is there; five seconds were too few twice on a build machine that stood still

#ifdef Q_OS_LINUX
/// A connected socket without any event loop: the kernel completes the connection, the server has not accepted it yet.
int dial(quint16 port) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return fd >= 0 && ::connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0 ? fd : -1;
}
#endif

/// Haversine with R = 6371 km, written out here so the test does not check the server's distance with the server's own function.
double greatCircleKm(double lat1, double lng1, double lat2, double lng2) {
    const double rad = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * rad, dLng = (lng2 - lng1) * rad;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) + std::cos(lat1 * rad) * std::cos(lat2 * rad) * std::sin(dLng / 2) * std::sin(dLng / 2);
    return 2 * 6371.0 * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

/// A phone: one WebSocket to the server, everything it received, and how it was closed.
class Phone : public QObject {
public:
    explicit Phone(const QString& url) : socket_(url.left(url.size() - 1)) {  // the Origin header: the page's own address
        connect(&socket_, &QWebSocket::textMessageReceived, this, [this](const QString& m) {
            const QByteArray bytes = m.toUtf8();
            if (const auto bad = checkServerMessage(bytes)) schemaErrors << *bad;
            inbox.append(QJsonDocument::fromJson(bytes).object());
        });
        // QWebSocket parses what it received in a queued slot but emits disconnected directly. When the last message and the end of the
        // connection arrive together (always on Windows), disconnected comes first and the message and close code a moment later.
        connect(&socket_, &QWebSocket::disconnected, this, [this] { QTimer::singleShot(50, this, [this] { closed = true; }); });
        socket_.open(QUrl(QString(url).replace(QLatin1String("http"), QLatin1String("ws")) + QStringLiteral("ws")));
    }
    bool connected() {
        return QTest::qWaitFor([this] { return closed || socket_.state() == QAbstractSocket::ConnectedState; }, kWaitMs) && !closed;
    }
    bool waitClosed() {
        return QTest::qWaitFor([this] { return closed; }, kWaitMs);
    }
    int code() const { return static_cast<int>(socket_.closeCode()); }
    void sendRaw(const QString& text) { socket_.sendTextMessage(text); }
    QString send(const QString& type, const QJsonObject& payload = {}) {
        const QString id = QStringLiteral("c%1").arg(++next_);
        const QJsonObject o{{"v", 1}, {"type", type}, {"id", id}, {"payload", payload}};
        sendRaw(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
        return id;
    }
    /// Sends and waits for the one direct reply. Empty when the connection ended without one.
    QJsonObject ask(const QString& type, const QJsonObject& payload = {}) {
        const QString id = send(type, payload);
        QJsonObject reply;
        (void)QTest::qWaitFor([&] { return (reply = replyTo(id), !reply.isEmpty()) || closed; }, kWaitMs);
        return reply;
    }
    QJsonObject replyTo(const QString& id) const {
        for (const QJsonObject& m : inbox) {
            if (m.value(QStringLiteral("re")).toString() == id) return m;
        }
        return {};
    }
    /// The last message of a type; waits until at least `count` arrived.
    QJsonObject waitFor(const QString& type, int count = 1) {
        (void)QTest::qWaitFor([&] { return received(type) >= count || closed; }, kWaitMs);
        for (int i = inbox.size() - 1; i >= 0; --i) {
            if (inbox.at(i).value(QStringLiteral("type")) == type) return inbox.at(i).value(QStringLiteral("payload")).toObject();
        }
        return {};
    }
    int received(const QString& type) const {
        int n = 0;
        for (const QJsonObject& m : inbox) n += m.value(QStringLiteral("type")) == type ? 1 : 0;
        return n;
    }
    QStringList types() const {
        QStringList out;
        for (const QJsonObject& m : inbox) out << m.value(QStringLiteral("type")).toString();
        return out;
    }
    QWebSocket& socket() { return socket_; }

    QVector<QJsonObject> inbox;
    QStringList schemaErrors;
    bool closed = false;

private:
    QWebSocket socket_;
    int next_ = 0;
};

QString codeOf(const QJsonObject& reply) {
    const QJsonObject p = reply.value(QStringLiteral("payload")).toObject();
    return reply.value(QStringLiteral("type")) == QLatin1String("error") ? p.value(QStringLiteral("code")).toString() : reply.value(QStringLiteral("type")).toString();
}
QJsonObject payloadOf(const QJsonObject& reply) { return reply.value(QStringLiteral("payload")).toObject(); }

/// The log lines of the remote server's category while a test runs (message handler; restored by the destructor).
class LogCapture {
public:
    LogCapture() { previous_ = qInstallMessageHandler(&LogCapture::handler); lines().clear(); }
    ~LogCapture() { qInstallMessageHandler(previous_); }
    static QStringList& lines() { static QStringList l; return l; }
    int count(const QString& needle) const { int n = 0; for (const QString& l : lines()) n += l.contains(needle) ? 1 : 0; return n; }

private:
    static void handler(QtMsgType, const QMessageLogContext&, const QString& message) { lines() << message; }
    QtMessageHandler previous_ = nullptr;
};

/// remote/protocol/vectors.json: the example data the page, the mock and this server are all held to (ruling 404).
QJsonObject protocolVectors() {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"));
    if (!f.open(QIODevice::ReadOnly)) qFatal("cannot read remote/protocol/vectors.json");
    return QJsonDocument::fromJson(f.readAll()).object();
}
/// A vector's `parts` ([[text, repeat], ...]) as the text it stands for.
QString expandParts(const QJsonArray& parts) {
    QString out;
    for (const QJsonValue& part : parts) {
        const QJsonArray pair = part.toArray();
        for (int i = 0; i < pair.at(1).toInt(); ++i) out += pair.at(0).toString();
    }
    return out;
}

/// The real disk, with a switch that makes every rename onto `target` fail as a lock or a full disk would.
class GatedFileOps final : public storage::FileOps {
public:
    common::Result<QByteArray> readAll(const QString& p) override { return real_.readAll(p); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override { return real_.createTruncate(p); }
    common::Status replace(const QString& a, const QString& b) override {
        if (failWith != nullptr && b.endsWith(target)) return common::Status::failure(failWith, "gated");
        return real_.replace(a, b);
    }
    common::Status syncDir(const QString& d) override { return real_.syncDir(d); }
    common::Status remove(const QString& p) override { return real_.remove(p); }
    bool exists(const QString& p) override { return real_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return real_.listFiles(d); }
    void pause(int ms) override {
        pausedMs += ms;
        real_.pause(ms);
    }
    QString target;
    const char* failWith = nullptr;
    int pausedMs = 0;

private:
    storage::FileOps& real_ = storage::platformFileOps();
};

/// A city list that is still being read (the app's CityTable at first, plan 3 of 1.0.2) or whose read failed. It counts every question.
class UnreadyCities final : public CityDirectory {
public:
    QVector<City> search(const QString&, int) const override {
        ++searched;
        return {};
    }
    std::optional<City> byId(int) const override {
        ++looked;
        return std::nullopt;
    }
    /// Only the question of the test's own setCoords point counts: the fake wall's dashboard asks for the wall's place at every snapshot.
    std::optional<City> nearest(double lat, double lng) const override {
        if (lat == kAskedLat && lng == kAskedLng) ++nearestAsked;
        return std::nullopt;
    }
    static constexpr double kAskedLat = 35.6892, kAskedLng = 51.389;
    bool ready() const override { return isReady; }
    bool failed() const override { return isFailed; }
    void warm() const override { ++warmed; }

    bool isReady = false, isFailed = false;
    mutable int searched = 0, looked = 0, nearestAsked = 0, warmed = 0;
};

/// A city list that becomes ready while a phone is at work, as the app's CityTable does when its background read ends: until then the commands answer Busy
/// and the wall is not at a city (location.cityId null); after it the wall's place is the city `cityId` (the app then asks the server to refresh its
/// dashboard). Changing `cityId` later stands for any other dashboard that comes at any moment.
class LateCities final : public CityDirectory {
public:
    QVector<City> search(const QString&, int) const override { return {}; }
    std::optional<City> byId(int) const override { return std::nullopt; }
    std::optional<City> nearest(double lat, double lng) const override {
        if (!isReady) return std::nullopt;
        City c;
        c.id = cityId;
        c.name = QStringLiteral("Late");
        c.lat = exact ? lat : lat + 1.0;   // exactly the asked point: the fake wall then reports it as a city; one degree away it is the nearest city, not the place
        c.lng = lng;
        c.zone = QStringLiteral("Asia/Riyadh");
        return c;
    }
    bool ready() const override { return isReady; }
    bool isReady = false;
    bool exact = true;
    int cityId = 777;
};

struct Wall {
    QTemporaryDir dir;
    std::unique_ptr<FakeWall> wall;
    QVector<QHostAddress> addresses;

    explicit Wall(const RemoteLimits& limits = RemoteLimits(), storage::FileOps* fileOps = nullptr, const CityDirectory* cities = nullptr)
        : limits_(limits), fileOps_(fileOps), cities_(cities) { start(); }
    void start(quint16 port = 0) {
        wall.reset();
        testhost::WallOptions o;
        o.dataDir = dir.path();
        o.contentDir = QStringLiteral(MITHNAH_CONTENT_DIR);
        o.fileOps = fileOps_;
        o.cities = cities_;
        o.remote.port = port;
        o.remote.limits = limits_;
        o.remote.addresses = [this] { return addresses; };
        QString error;
        wall = FakeWall::create(o, error);
        if (!wall) qFatal("%s", qPrintable(error));
    }
    FakeWall* operator->() const { return wall.get(); }
    QString url() const { return wall->server().url(); }

private:
    RemoteLimits limits_;
    storage::FileOps* fileOps_;
    const CityDirectory* cities_;
};

/// A paired phone, snapshot received. Opens the pairing screen when needed.
struct Paired {
    std::unique_ptr<Phone> phone;
    QString deviceId;
    QString token;
};
Paired pair(Wall& w, const QString& name = QStringLiteral("هاتف")) {
    if (!w->server().pairing().open) w->server().openPairing();
    Paired p;
    p.phone = std::make_unique<Phone>(w.url());
    if (!p.phone->connected()) return p;
    const QJsonObject r = p.phone->ask(QStringLiteral("auth.pair"), {{"method", "qr"}, {"pairToken", w->server().pairing().token}, {"deviceName", name}});
    p.deviceId = payloadOf(r).value(QStringLiteral("deviceId")).toString();
    p.token = payloadOf(r).value(QStringLiteral("deviceToken")).toString();
    p.phone->waitFor(QStringLiteral("state.snapshot"));
    return p;
}
/// One auth.pair with this QR token on its own connection: the reply. A refused phone is closed before this returns; a paired one leaves.
QJsonObject pairWithToken(Wall& w, const QString& token) {
    Phone p(w.url());
    if (!p.connected()) return QJsonObject();
    const QJsonObject r = p.ask(QStringLiteral("auth.pair"), {{"method", "qr"}, {"pairToken", token}, {"deviceName", "هاتف"}});
    if (codeOf(r) != QLatin1String("auth.paired")) p.waitClosed();
    return r;
}
std::unique_ptr<Phone> resume(Wall& w, const QString& token, QJsonObject* reply = nullptr) {
    auto p = std::make_unique<Phone>(w.url());
    if (!p->connected()) return p;
    const QJsonObject r = p->ask(QStringLiteral("auth.resume"), {{"deviceToken", token}});
    if (reply != nullptr) *reply = r;
    if (codeOf(r) == QLatin1String("auth.ok")) p->waitFor(QStringLiteral("state.snapshot"));
    return p;
}

RemoteLimits noIpLimit() {
    RemoteLimits l;
    l.ipFailures = 1000000;
    return l;
}
RemoteLimits fastTimers() {
    RemoteLimits l;
    l.headTimeoutMs = 400;
    l.authTimeoutMs = 400;
    l.closeLingerMs = 400;
    l.pingIntervalMs = 150;
    return l;
}

QString wrongFor(const QString& code) { return code == QLatin1String("000000") ? QStringLiteral("000001") : QStringLiteral("000000"); }

#define OK_OUTGOING(w) QCOMPARE((w)->server().stats().outgoingInvalid, quint64(0))

}  // namespace

class TestRemoteServer : public QObject {
    Q_OBJECT
private slots:
    void pairByQrThenResumeAfterRestart() {
        Wall w;
        const QString url = w->server().url();
        QVERIFY(w->server().openPairing());
        const QString token = w->server().pairing().token;
        QCOMPARE(w->server().pairingUrl(), url + QStringLiteral("#p=") + token);
        QSignalSpy paired(&w->server(), &RemoteServer::devicePaired);
        const Paired p = pair(w, QStringLiteral("هاتف الإمام"));
        QCOMPARE(p.phone->types(), (QStringList{"auth.paired", "state.snapshot"}));
        QCOMPARE(p.token.size(), 43);
        QCOMPARE(paired.size(), 1);
        QCOMPARE(paired.at(0).at(1).toString(), QStringLiteral("هاتف الإمام"));
        QVERIFY(w->server().pairing().token != token);  // one QR, one phone
        const QJsonObject snapshot = p.phone->waitFor(QStringLiteral("state.snapshot"));
        QCOMPARE(snapshot.value(QStringLiteral("dashboard"))[QStringLiteral("connection")][QStringLiteral("url")].toString(), url);

        // The used token pairs nobody else.
        Phone second(url);
        QVERIFY(second.connected());
        QCOMPARE(codeOf(second.ask(QStringLiteral("auth.pair"), {{"method", "qr"}, {"pairToken", token}, {"deviceName", "x"}})), QStringLiteral("pair_expired"));
        QVERIFY(second.waitClosed());
        QCOMPARE(second.code(), 4401);

        const QString epoch = w->state().epoch();
        const quint16 port = w->server().port();
        QVERIFY(p.phone->socket().state() == QAbstractSocket::ConnectedState);
        w->server().stop();
        QVERIFY(p.phone->waitClosed());
        QCOMPARE(p.phone->code(), 1001);
        QCOMPARE(p.phone->waitFor(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("server_shutdown"));
        w.start(port);
        QJsonObject reply;
        const auto again = resume(w, p.token, &reply);
        QCOMPARE(codeOf(reply), QStringLiteral("auth.ok"));
        QCOMPARE(payloadOf(reply).value(QStringLiteral("deviceId")).toString(), p.deviceId);
        QVERIFY(payloadOf(reply).value(QStringLiteral("epoch")).toString() != epoch);
        QVERIFY(!payloadOf(reply).contains(QStringLiteral("deviceToken")));
        OK_OUTGOING(w);
    }

    /// Plan 3 of 1.0.2: while the city list is read in the background the three city commands answer busy with retryAfterSec, ask it to start,
    /// and touch nothing; a list that could not be read answers internal; a ready one answers as before.
    void searchWhileNotReadyIsBusy() {
        UnreadyCities cities;
        Wall w(RemoteLimits(), nullptr, &cities);
        const Paired p = pair(w);
        const config::Location before = w->config().config().location;
        const auto sourceBefore = w->config().config().locationSource;
        QSignalSpy applied(&w->server(), &RemoteServer::commandApplied);
        const QJsonObject search{{"query", "كربلاء"}, {"limit", 5}};
        const QJsonObject setCity{{"cityId", 1}, {"confirmFar", true}};
        const QJsonObject setCoords{{"lat", UnreadyCities::kAskedLat}, {"lng", UnreadyCities::kAskedLng}, {"source", "manual"}, {"confirmFar", true}};
        const auto expectBusy = [&](const QString& type, const QJsonObject& payload) {
            w->advance(10000);   // the per-session buckets
            const QJsonObject r = p.phone->ask(type, payload);
            QCOMPARE(codeOf(r), QStringLiteral("busy"));
            QCOMPARE(payloadOf(r).value(QStringLiteral("retryAfterSec")).toInt(), 2);
            QVERIFY(!payloadOf(r).contains(QStringLiteral("reason")));
        };
        expectBusy(QStringLiteral("location.searchCities"), search);
        expectBusy(QStringLiteral("location.setCity"), setCity);
        expectBusy(QStringLiteral("location.setCoords"), setCoords);
        QCOMPARE(cities.warmed, 3);   // each one asked the list to start
        QCOMPARE(cities.searched + cities.looked + cities.nearestAsked, 0);
        QCOMPARE(applied.size(), 0);
        QVERIFY(!w->server().locationProposal().has_value());
        QVERIFY(w->config().config().location.lat == before.lat && w->config().config().location.lng == before.lng);
        QCOMPARE(w->config().config().locationSource, sourceBefore);

        cities.isFailed = true;   // the one read failed: not busy for ever
        const QVector<std::pair<QString, QJsonObject>> asked{{QStringLiteral("location.searchCities"), search}, {QStringLiteral("location.setCity"), setCity}, {QStringLiteral("location.setCoords"), setCoords}};
        for (const auto& a : asked) {
            w->advance(10000);
            const QJsonObject r = p.phone->ask(a.first, a.second);
            QCOMPARE(codeOf(r), QStringLiteral("internal"));
            QVERIFY(!payloadOf(r).contains(QStringLiteral("retryAfterSec")));
        }
        QCOMPARE(cities.warmed, 3);   // and nothing starts it again
        QCOMPARE(cities.searched + cities.looked + cities.nearestAsked, 0);

        cities.isFailed = false;
        cities.isReady = true;
        w->advance(10000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("location.searchCities"), search)), QStringLiteral("location.cities"));
        QCOMPARE(cities.searched, 1);
        w->advance(10000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("location.setCity"), setCity)), QStringLiteral("not_found"));
        QCOMPARE(cities.warmed, 3);
        OK_OUTGOING(w);
    }

    /// UX-C3 and UX-C4 (ruling 539): the refusals of the pairing path say what is true. A closed pairing screen has no code to scan; a wrong code
    /// is refused while the screen is open. The texts are remote/protocol/vectors.json (pairingMessages), the same the mock and the page specs read.
    void pairingRefusalsSayWhatIsTrue() {
        const QJsonObject want = protocolVectors().value(QStringLiteral("pairingMessages")).toObject();
        const auto text = [&](const char* key) { return want.value(QLatin1String(key)).toObject().value(QStringLiteral("messageAr")).toString(); };
        QCOMPARE(messageAr(ErrorReason::PairingClosed), text("closed"));
        QCOMPARE(messageAr(ErrorReason::WrongCode), text("wrongCode"));
        QCOMPARE(QString::fromLatin1(reasonName(ErrorReason::PairingClosed)), want.value(QStringLiteral("closed")).toObject().value(QStringLiteral("reason")).toString());
        QCOMPARE(QString::fromLatin1(reasonName(ErrorReason::WrongCode)), want.value(QStringLiteral("wrongCode")).toObject().value(QStringLiteral("reason")).toString());

        Wall w(noIpLimit());
        const auto pairWith = [&](const QJsonObject& payload) {
            Phone p(w.url());
            if (!p.connected()) return QJsonObject();
            const QJsonObject r = p.ask(QStringLiteral("auth.pair"), payload);
            p.waitClosed();
            return payloadOf(r);
        };
        const QJsonObject byCode{{"method", "code"}, {"code", "123456"}, {"deviceName", "x"}};
        const QJsonObject byQr{{"method", "qr"}, {"pairToken", QString(43, QLatin1Char('A'))}, {"deviceName", "x"}};

        // never opened, and closed again after being open: no code is shown, so the text says how to open the screen and never "scan the one now shown"
        for (int round = 0; round < 2; ++round) {
            for (const QJsonObject& payload : {byCode, byQr}) {
                const QJsonObject e = pairWith(payload);
                QCOMPARE(e.value(QStringLiteral("code")).toString(), QStringLiteral("pair_expired"));
                QCOMPARE(e.value(QStringLiteral("reason")).toString(), QStringLiteral("pairing_closed"));
                QCOMPARE(e.value(QStringLiteral("messageAr")).toString(), text("closed"));
                QVERIFY(!e.value(QStringLiteral("messageAr")).toString().contains(QStringLiteral("الظاهرة الآن")));
            }
            if (round == 0) { QVERIFY(w->server().openPairing()); w->server().closePairing(); }
        }

        // open: a wrong code says so, and that the code changes; the screen is NOT said to be closed
        QVERIFY(w->server().openPairing());
        const QString shown = w->server().pairing().code;
        const QJsonObject wrong = pairWith(QJsonObject{{"method", "code"}, {"code", wrongFor(shown)}, {"deviceName", "x"}});
        QCOMPARE(wrong.value(QStringLiteral("code")).toString(), QStringLiteral("auth_failed"));
        QCOMPARE(wrong.value(QStringLiteral("reason")).toString(), QStringLiteral("wrong_code"));
        QCOMPARE(wrong.value(QStringLiteral("messageAr")).toString(), text("wrongCode"));
        QCOMPARE(wrong.value(QStringLiteral("attemptsLeft")).toInt(-1), 4);
        QVERIFY(!wrong.value(QStringLiteral("messageAr")).toString().contains(QStringLiteral("افتح شاشة")));
        // a wrong token while open keeps the code's own text (a code IS shown), with no reason
        const QJsonObject token = pairWith(byQr);
        QCOMPARE(token.value(QStringLiteral("code")).toString(), QStringLiteral("pair_expired"));
        QVERIFY(!token.contains(QStringLiteral("reason")));
        QCOMPARE(token.value(QStringLiteral("messageAr")).toString(), messageAr(ErrorCode::PairExpired));
        // the lock after five wrong tries keeps its own text too, and a resume with an unknown token keeps «افتح شاشة…» (the phone is no longer paired)
        for (int i = 0; i < 3; ++i) (void)pairWith(QJsonObject{{"method", "code"}, {"code", wrongFor(shown)}, {"deviceName", "x"}});
        const QJsonObject locked = pairWith(QJsonObject{{"method", "code"}, {"code", wrongFor(shown)}, {"deviceName", "x"}});
        QCOMPARE(locked.value(QStringLiteral("code")).toString(), QStringLiteral("pair_code_locked"));
        QVERIFY(!locked.contains(QStringLiteral("reason")));
        OK_OUTGOING(w);
    }

    void pairByCode() {
        Wall w(noIpLimit());
        QVERIFY(w->server().openPairing());
        const PairingView before = w->server().pairing();
        const auto attempt = [&](const QString& code, int* closeCode = nullptr) {
            Phone p(w.url());
            if (!p.connected()) return QJsonObject();
            const QJsonObject r = p.ask(QStringLiteral("auth.pair"), {{"method", "code"}, {"code", code}, {"deviceName", "هاتف"}});
            if (codeOf(r) != QLatin1String("auth.paired")) p.waitClosed();
            if (closeCode != nullptr) *closeCode = p.code();
            return r;
        };
        for (int left = 4; left >= 1; --left) {
            int closeCode = 0;
            const QJsonObject r = attempt(wrongFor(before.code), &closeCode);
            QCOMPARE(codeOf(r), QStringLiteral("auth_failed"));
            QCOMPARE(payloadOf(r).value(QStringLiteral("attemptsLeft")).toInt(-1), left);
            QCOMPARE(closeCode, 4401);
        }
        QCOMPARE(codeOf(attempt(wrongFor(before.code))), QStringLiteral("pair_code_locked"));
        QCOMPARE(w->server().pairing().token, before.token);  // the QR is not touched
        QCOMPARE(w->server().pairing().attemptsLeft, 5);
        QCOMPARE(codeOf(attempt(w->server().pairing().code)), QStringLiteral("auth.paired"));
        // The global trip: 31 wrong codes in ten minutes (5 so far), then even the right code waits while the QR works.
        for (int i = 0; i < 26; ++i) (void)attempt(wrongFor(w->server().pairing().code));
        const QJsonObject tripped = attempt(w->server().pairing().code);
        QCOMPARE(codeOf(tripped), QStringLiteral("rate_limited"));
        QVERIFY(payloadOf(tripped).value(QStringLiteral("retryAfterSec")).toInt() >= 55);
        QVERIFY(!pair(w).token.isEmpty());
        w->advance(60000);
        QCOMPARE(codeOf(attempt(w->server().pairing().code)), QStringLiteral("auth.paired"));
        OK_OUTGOING(w);
    }

    /// Ruling 726 (README 3.2, "The previous QR token") through the server: a phone that scanned before a timed rotation pairs after it, once, and that pairing
    /// ends the token shown on the wall too. Dead tokens count toward the 5 failures per address as any wrong token does.
    void aScannedTokenPairsAfterOneTimedRotation() {
        Wall w;
        QVERIFY(w->server().openPairing());
        const QString scanned = w->server().pairing().token;
        w->advance(120000);
        const QString shown = w->server().pairing().token;
        QVERIFY(shown != scanned);
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("auth.paired"));
        QCOMPARE(w->secrets().devices().size(), 1);
        QVERIFY(w->server().pairing().token != shown);
        for (const QString& dead : {scanned, shown, scanned, shown, scanned}) {
            const QJsonObject r = pairWithToken(w, dead);
            QCOMPARE(codeOf(r), QStringLiteral("pair_expired"));
            QVERIFY(!payloadOf(r).contains(QStringLiteral("reason")));   // the screen is open
        }
        {   // five failures: even the right one waits. The frame is not parsed then, so the refusal names no request and ask() cannot find it.
            Phone blocked(w.url());
            QVERIFY(blocked.connected());
            (void)blocked.send(QStringLiteral("auth.pair"), {{"method", "qr"}, {"pairToken", w->server().pairing().token}, {"deviceName", "هاتف"}});
            QVERIFY(blocked.waitClosed());
            QCOMPARE(blocked.inbox.size(), 1);
            QCOMPARE(codeOf(blocked.inbox.first()), QStringLiteral("rate_limited"));
        }
        QCOMPARE(w->secrets().devices().size(), 1);
        OK_OUTGOING(w);
    }

    /// Ruling 726: what ends the previous token, through the server: the second timed rotation, a pairing with the token shown, a pairing with the six digits,
    /// and the closing of the screen.
    void whatEndsThePreviousToken() {
        Wall w(noIpLimit());
        const auto scanThenRotate = [&] {
            (void)w->server().openPairing();
            const QString scanned = w->server().pairing().token;
            w->advance(120000);
            return scanned;
        };
        QString scanned = scanThenRotate();
        w->advance(120000);
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("pair_expired"));

        scanned = scanThenRotate();
        QCOMPARE(codeOf(pairWithToken(w, w->server().pairing().token)), QStringLiteral("auth.paired"));
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("pair_expired"));

        scanned = scanThenRotate();
        {
            Phone p(w.url());
            QVERIFY(p.connected());
            QCOMPARE(codeOf(p.ask(QStringLiteral("auth.pair"), {{"method", "code"}, {"code", w->server().pairing().code}, {"deviceName", "هاتف"}})), QStringLiteral("auth.paired"));
        }
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("pair_expired"));

        scanned = scanThenRotate();
        w->server().closePairing();
        const QJsonObject closed = pairWithToken(w, scanned);
        QCOMPARE(codeOf(closed), QStringLiteral("pair_expired"));
        QCOMPARE(payloadOf(closed).value(QStringLiteral("reason")).toString(), QStringLiteral("pairing_closed"));
        QVERIFY(w->server().openPairing());
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("pair_expired"));
        QCOMPARE(w->secrets().devices().size(), 2);
        OK_OUTGOING(w);
    }

    /// Ruling 726: an attempt that consumes nothing leaves the previous token as it was. The wall is full of phones at work, then one becomes idle.
    void serverFullLeavesThePreviousTokenValid() {
        Wall w;
        std::vector<Paired> d;
        for (int i = 0; i < 4; ++i) d.push_back(pair(w, QStringLiteral("هاتف %1").arg(i + 1)));
        std::vector<std::unique_ptr<Phone>> second;
        for (const Paired& p : d) second.push_back(resume(w, p.token));
        QCOMPARE(w->server().stats().authOk, quint64(8));
        QVERIFY(w->server().openPairing());
        const QString scanned = w->server().pairing().token;
        w->advance(120000);
        for (int i = 0; i < 4; ++i) {   // nobody is idle
            QVERIFY(!d.at(static_cast<size_t>(i)).phone->ask(QStringLiteral("state.get")).isEmpty());
            QVERIFY(!second.at(static_cast<size_t>(i))->ask(QStringLiteral("state.get")).isEmpty());
        }
        const QString shown = w->server().pairing().token;
        QVERIFY(shown != scanned);
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("server_full"));
        QCOMPARE(w->server().pairing().token, shown);
        QCOMPARE(w->secrets().devices().size(), 4);
        w->advance(61000);              // all are idle now; the token is about 3 minutes old
        QCOMPARE(w->server().pairing().token, shown);
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("auth.paired"));
        QCOMPARE(w->secrets().devices().size(), 5);
        OK_OUTGOING(w);
    }

    /// Ruling 726 with the server's review: a pairing with the PREVIOUS token that fails because the store is locked answers `busy` (the phone did nothing wrong), consumes nothing, does not count
    /// as a failure, and leaves the previous token as it was: the same phone, with the same previous token, pairs once the store works again.
    void busyWithThePreviousTokenLeavesItValid() {
        GatedFileOps disk;
        Wall w(RemoteLimits(), &disk);
        QVERIFY(w->server().openPairing());
        const QString scanned = w->server().pairing().token;
        w->advance(120000);
        const QString shown = w->server().pairing().token;
        QVERIFY(shown != scanned);                                   // the scanned one is now the previous token
        disk.target = QStringLiteral("/secrets.json");
        disk.failWith = storage::kErrTransient;                      // the store fails (once: it is switched off before the next try)
        const auto failuresBefore = w->server().stats().authFailures;
        const QJsonObject busy = pairWithToken(w, scanned);
        QCOMPARE(codeOf(busy), QStringLiteral("busy"));
        QCOMPARE(w->server().stats().authFailures, failuresBefore);   // not the phone's failure
        QVERIFY(payloadOf(busy).value(QStringLiteral("retryAfterSec")).toInt() >= 1);
        QCOMPARE(w->secrets().devices().size(), 0);                   // nothing was created
        QCOMPARE(w->server().pairing().token, shown);                // the token shown was not touched
        disk.failWith = nullptr;
        w->advance(10000);                                           // past the store's own wait
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("auth.paired"));   // the same previous token, now accepted
        QCOMPARE(w->secrets().devices().size(), 1);
        QVERIFY(w->server().pairing().token != shown);               // and that pairing ended the screen's token too, as ever
        QCOMPARE(codeOf(pairWithToken(w, scanned)), QStringLiteral("pair_expired"));   // once only
        OK_OUTGOING(w);
    }

    /// S15: every client type before auth gets auth_required, 4401, and nothing changes. So do wall-only and unknown names.
    void authMatrix_data() {
        QTest::addColumn<QString>("type");
        QStringList types = RemoteServer::dispatchedTypes() + wallOnlyTypes();
        types << QStringLiteral("no.such") << QStringLiteral("AUTH.PAIR") << QStringLiteral("state.snapshot");
        QVERIFY(types.size() > 40);
        for (const QString& t : types) QTest::newRow(qPrintable(t)) << t;
    }
    void authMatrix() {
        static Wall w(noIpLimit());
        QFETCH(QString, type);
        // With the schema-valid example payload where there is one: it must be the missing auth that refuses it.
        QJsonObject payload;
        const QDir dir(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/examples/valid"));
        for (const QString& f : dir.entryList({QStringLiteral("c-*.json")})) {
            QFile file(dir.filePath(f));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QJsonObject m = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("message")).toObject();
            if (m.value(QStringLiteral("type")) == type) payload = m.value(QStringLiteral("payload")).toObject();
        }
        const qint64 rev = w->state().rev();
        const quint64 run = w->server().stats().commandsRun;
        Phone p(w.url());
        QVERIFY(p.connected());
        const QJsonObject r = p.ask(type, payload);
        QCOMPARE(codeOf(r), QStringLiteral("auth_required"));
        // Whatever follows on the closing connection is ignored too.
        p.send(QStringLiteral("state.get"));
        QVERIFY(p.waitClosed());
        QCOMPARE(p.code(), 4401);
        QCOMPARE(p.inbox.size(), 1);
        QCOMPARE(w->state().rev(), rev);
        QCOMPARE(w->server().stats().commandsRun, run);
        QVERIFY(!w->server().timeProposal().has_value());
        OK_OUTGOING(w);
    }

    void preAuthRefusals_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("code");
        QTest::addColumn<int>("close");
        const auto row = [](const char* n, const char* text, const char* code, int close) { QTest::newRow(n) << QString::fromUtf8(text) << QString::fromLatin1(code) << close; };
        const QByteArray token(43, 'A');
        row("not json", "hello", "bad_json", 4400);
        row("duplicate", R"({"v":1,"type":"auth.resume","id":"a","id":"b","payload":{}})", "bad_json", 4400);
        row("array", "[]", "bad_envelope", 4400);
        row("version", R"({"v":2,"type":"auth.resume","id":"a","payload":{}})", "unsupported_version", 4400);
        row("bad payload", R"({"v":1,"type":"auth.resume","id":"a","payload":{}})", "invalid_payload", 4400);
        row("unknown token", "{\"v\":1,\"type\":\"auth.resume\",\"id\":\"a\",\"payload\":{\"deviceToken\":\"" + token + "\"}}", "auth_failed", 4401);
        row("pairing closed", "{\"v\":1,\"type\":\"auth.pair\",\"id\":\"a\",\"payload\":{\"method\":\"qr\",\"pairToken\":\"" + token + "\",\"deviceName\":\"x\"}}", "pair_expired", 4401);
    }
    void preAuthRefusals() {
        static Wall w(noIpLimit());
        QFETCH(QString, text);
        QFETCH(QString, code);
        QFETCH(int, close);
        const quint64 failures = w->server().stats().authFailures;
        Phone p(w.url());
        QVERIFY(p.connected());
        p.sendRaw(text);
        QVERIFY(p.waitClosed());
        QCOMPARE(p.inbox.size(), 1);
        QCOMPARE(codeOf(p.inbox.first()), code);
        QCOMPARE(p.code(), close);
        QCOMPARE(w->server().stats().authFailures, failures + 1);
        OK_OUTGOING(w);
    }

    void sizeLimitAndBinary() {
        Wall w(noIpLimit());
        const Paired p = pair(w);
        // Exactly 8192 bytes is a message (valid JSON, padded); one more is not.
        const QString valid = QStringLiteral(R"({"v":1,"type":"state.get","id":"big","payload":{}})");
        p.phone->sendRaw(valid + QString(8192 - valid.size(), QLatin1Char(' ')));
        QVERIFY(QTest::qWaitFor([&] { return !p.phone->replyTo(QStringLiteral("big")).isEmpty(); }, kWaitMs));
        p.phone->sendRaw(QString(8193, QLatin1Char(' ')));
        QVERIFY(p.phone->waitClosed());

        quint64 failures = w->server().stats().authFailures;
        Phone large(w.url());
        QVERIFY(large.connected());
        large.sendRaw(QString(8193, QLatin1Char(' ')));
        QVERIFY(large.waitClosed());
        QTRY_COMPARE(w->server().stats().authFailures, failures + 1);

        Phone binary(w.url());
        QVERIFY(binary.connected());
        binary.socket().sendBinaryMessage("x");
        QVERIFY(binary.waitClosed());
        QCOMPARE(binary.code(), 1003);
        QTRY_COMPARE(w->server().stats().authFailures, failures + 2);
    }

    void ipBackoffBlocksEvenTheRightToken() {
        Wall w;
        const Paired p = pair(w);
        for (int i = 0; i < 5; ++i) {
            Phone bad(w.url());
            QVERIFY(bad.connected());
            QCOMPARE(codeOf(bad.ask(QStringLiteral("state.get"))), QStringLiteral("auth_required"));
            QVERIFY(bad.waitClosed());
        }
        QJsonObject r;
        auto blocked = resume(w, p.token, &r);
        QVERIFY(r.isEmpty());  // the frame is not parsed, so the refusal cannot say which message it answers
        QVERIFY(blocked->waitClosed());
        QCOMPARE(blocked->code(), 4401);
        QCOMPARE(codeOf(blocked->inbox.first()), QStringLiteral("rate_limited"));
        QVERIFY(payloadOf(blocked->inbox.first()).value(QStringLiteral("retryAfterSec")).toInt() >= 25);
        // A connection that is already authenticated is not affected.
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("state.get"))), QStringLiteral("state.snapshot"));
        w->advance(31000);
        resume(w, p.token, &r);
        QCOMPARE(codeOf(r), QStringLiteral("auth.ok"));
        OK_OUTGOING(w);
    }

    void authTimeout() {
        Wall w(fastTimers());
        Phone p(w.url());
        QVERIFY(p.connected());
        QVERIFY(p.waitClosed());
        QCOMPARE(p.code(), 4401);
        QCOMPARE(codeOf(p.inbox.first()), QStringLiteral("auth_required"));
        QCOMPARE(w->server().stats().authTimeouts, quint64(1));
    }

    /// S13, S14: one reply, then the push, and every other phone gets the push too.
    void commandsAndPushes() {
        Wall w;
        const Paired a = pair(w);
        const Paired b = pair(w);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("slideshow.next"))), QStringLiteral("no_deck"));
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.next"))), QStringLiteral("tracker_closed"));
        a.phone->inbox.clear();
        const QJsonObject opened = a.phone->ask(QStringLiteral("library.open"), {{"kind", "dua"}, {"id", "kumayl"}});
        QCOMPARE(codeOf(opened), QStringLiteral("ack"));
        const qint64 rev = static_cast<qint64>(payloadOf(opened).value(QStringLiteral("rev")).toDouble());
        QCOMPARE(a.phone->waitFor(QStringLiteral("state.slideshow")).value(QStringLiteral("rev")).toDouble(), double(rev));
        QCOMPARE(a.phone->types(), (QStringList{"ack", "state.slideshow"}));
        const QJsonObject seen = b.phone->waitFor(QStringLiteral("state.slideshow"));
        QCOMPARE(seen.value(QStringLiteral("slideshow"))[QStringLiteral("deck")][QStringLiteral("id")].toString(), QStringLiteral("kumayl"));

        // The wall's own key press reaches the phones as well (old defect 9).
        QVERIFY(w->state().slideshowNext().applied());
        QCOMPARE(b.phone->waitFor(QStringLiteral("state.slideshow"), 2).value(QStringLiteral("slideshow"))[QStringLiteral("page")].toInt(), 1);
        // A stale phone gets a conflict and nothing happens.
        const QJsonObject stale = a.phone->ask(QStringLiteral("slideshow.close"), {{"ifRev", double(rev)}});
        QCOMPARE(codeOf(stale), QStringLiteral("conflict"));
        QCOMPARE(payloadOf(stale).value(QStringLiteral("currentRev")).toDouble(), double(w->state().topicRev(appstate::Topic::Slideshow)));
        QVERIFY(w->state().slideshow().snapshot().active);

        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("slideshow.goto"), {{"page", 9999}})), QStringLiteral("ack"));  // clamped
        const auto s = w->state().slideshow().snapshot();
        QCOMPARE(s.page, s.pageCount - 1);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("slideshow.blank"), {{"on", true}})), QStringLiteral("ack"));
        QVERIFY(w->state().slideshow().snapshot().blanked);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("slideshow.first"))), QStringLiteral("ack"));
        QVERIFY(!w->state().slideshow().snapshot().blanked);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("slideshow.close"))), QStringLiteral("ack"));

        for (const char* id : {"hidden-dua", "no-such", "custom-999"}) {
            QCOMPARE(codeOf(a.phone->ask(QStringLiteral("library.open"), {{"kind", QString::fromLatin1(id).startsWith(QLatin1String("custom")) ? "custom" : "dua"}, {"id", id}})), QStringLiteral("not_found"));
        }
        w->advance(5000);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("library.open"), {{"kind", "custom"}, {"id", "custom-1733900000000"}})), QStringLiteral("ack"));
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("library.open"), {{"kind", "tasbih"}, {"id", "tasbih-zahra"}})), QStringLiteral("ack"));

        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.open"), {{"rakahs", 3}})), QStringLiteral("ack"));
        QCOMPARE(b.phone->waitFor(QStringLiteral("state.tracker")).value(QStringLiteral("tracker"))[QStringLiteral("rakahs")].toInt(), 3);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.next"))), QStringLiteral("ack"));
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.setRakahs"), {{"rakahs", 4}})), QStringLiteral("ack"));
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.reset"))), QStringLiteral("ack"));
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.close"))), QStringLiteral("ack"));
        QVERIFY(a.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// Ruling 901: the phone gets the text of the shown page letter for letter, or none of it: never a cut, trimmed or filtered one.
    void thePagesTextIsWholeOrNotThere() {
        Wall w;
        const Paired p = pair(w);
        w->paginator().maxLines = 1;
        const auto shown = [&] {
            w->advance(2000);   // the bucket of all messages refills
            return payloadOf(p.phone->ask(QStringLiteral("state.get"))).value(QStringLiteral("slideshow")).toObject();
        };
        /// The heading and then the lines; empty when pageText is null.
        const auto text = [&] {
            QStringList out;
            const QJsonValue v = shown().value(QStringLiteral("pageText"));
            if (v.isNull()) return out;
            out << v[QStringLiteral("heading")].toString();
            for (const QJsonValue& line : v[QStringLiteral("lines")].toArray()) out << line.toString();
            return out;
        };
        QVERIFY(shown().value(QStringLiteral("pageText")).isNull());   // no deck
        QCOMPARE(shown().value(QStringLiteral("fontPercent")).toInt(), 100);

        const QString ayah = QStringLiteral("وَهُوَ الْعَلِيُّ الْعَظِيْمُ") + QChar(0x06DD) + QStringLiteral("۲۵۵");
        const QString longest(kMaxPageTextCodePoints, QChar(0x0627));
        content::Deck deck = slideshowtest::makeDeck(QStringLiteral("page-text"), 0);
        const auto add = [&deck](const QString& kind, const QString& ar, const QString& heading = QString()) {
            content::Slide s;
            s.kind = kind;
            s.ar = ar;
            s.heading = heading;
            deck.slides.append(s);
        };
        add(QStringLiteral("note"), QStringLiteral("سطر أول\nسطرٌ  ثانٍ"), QStringLiteral("متى تُقرأ"));
        add(QStringLiteral("text"), ayah);
        add(QStringLiteral("text"), longest);
        add(QStringLiteral("text"), longest + QChar(0x0628));             // one letter too long
        add(QStringLiteral("text"), QStringLiteral("قبل\tبعد"));          // a control character: nothing is taken out of the text
        QStringList many;
        for (int i = 0; i <= kMaxPageLines; ++i) many << QStringLiteral("سطر %1").arg(i);
        add(QStringLiteral("note"), many.join(QLatin1Char('\n')));         // one line too many
        QVERIFY(w->state().openDeck(deck).applied());
        QCOMPARE(text(), (QStringList{QString(), deck.title}));
        const QVector<QStringList> expected = {QStringList{QStringLiteral("متى تُقرأ"), QStringLiteral("سطر أول"), QStringLiteral("سطرٌ  ثانٍ")}, QStringList{QString(), ayah},
                                               QStringList{QString(), longest}, QStringList(), QStringList(), QStringList()};
        for (int i = 0; i < expected.size(); ++i) {
            QVERIFY(w->state().slideshowGoto(i + 1).applied());
            QCOMPARE(text(), expected.at(i));
        }
        // blanked: the phone is not told what the wall hides, and has it back with the page
        QVERIFY(w->state().slideshowGoto(2).applied());
        QVERIFY(w->state().slideshowBlank(true).applied());
        QVERIFY(shown().value(QStringLiteral("pageText")).isNull());
        QVERIFY(w->state().slideshowBlank(false).applied());
        QCOMPARE(text(), expected.at(1));
        // another cut of the page under the same numbers is pushed, too
        w->paginator().maxLines = 3;
        QVERIFY(w->state().openDeck(slideshowtest::makeDeck(QStringLiteral("recut"), 5), 1).applied());
        const QJsonObject before = shown();
        p.phone->inbox.clear();
        w->paginator().maxLines = 4;
        QVERIFY(w->state().repaginateSlideshow().applied());
        const QJsonObject after = p.phone->waitFor(QStringLiteral("state.slideshow")).value(QStringLiteral("slideshow")).toObject();
        QCOMPARE(after.value(QStringLiteral("page")).toInt(-1), before.value(QStringLiteral("page")).toInt());
        QCOMPARE(after.value(QStringLiteral("pageCount")).toInt(-1), before.value(QStringLiteral("pageCount")).toInt());
        QCOMPARE(after.value(QStringLiteral("pageText"))[QStringLiteral("lines")].toArray().size(), 4);
        QVERIFY(w->state().slideshowClose().applied());
        QVERIFY(shown().value(QStringLiteral("pageText")).isNull());
        QVERIFY(p.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// Ruling 901: slideshow.font is one step of the wall's own size, for an open deck only.
    void theTextSizeMovesOneStepAndIsTold() {
        Wall w;
        const Paired a = pair(w);
        const Paired b = pair(w);
        const QString font = QStringLiteral("slideshow.font");
        const qint64 closed = w->state().rev();
        QCOMPARE(codeOf(a.phone->ask(font, {{"step", 1}})), QStringLiteral("no_deck"));
        QCOMPARE(w->fontPercent(), 100);
        QCOMPARE(w->state().rev(), closed);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("library.open"), {{"kind", "dua"}, {"id", "kumayl"}})), QStringLiteral("ack"));
        a.phone->waitFor(QStringLiteral("state.slideshow"));
        for (const QJsonObject& payload : {QJsonObject{{"step", 2}}, QJsonObject{{"step", 0.5}}, QJsonObject{{"step", "1"}}, QJsonObject{}}) {
            const QJsonObject refused = a.phone->ask(font, payload);
            QCOMPARE(codeOf(refused), QStringLiteral("invalid_payload"));
            QCOMPARE(payloadOf(refused).value(QStringLiteral("field")).toString(), QStringLiteral("step"));
        }
        QCOMPARE(w->fontPercent(), 100);

        a.phone->inbox.clear();
        b.phone->inbox.clear();
        const QJsonObject larger = a.phone->ask(font, {{"step", 1}});
        QCOMPARE(codeOf(larger), QStringLiteral("ack"));
        for (Phone* phone : {a.phone.get(), b.phone.get()}) {   // both phones hear of it, with the revision the ack names
            const QJsonObject push = phone->waitFor(QStringLiteral("state.slideshow"));
            QCOMPARE(push.value(QStringLiteral("rev")).toDouble(), payloadOf(larger).value(QStringLiteral("rev")).toDouble(-1));
            QCOMPARE(push.value(QStringLiteral("slideshow"))[QStringLiteral("fontPercent")].toInt(), 115);
        }
        QCOMPARE(a.phone->types(), (QStringList{"ack", "state.slideshow"}));
        w->advance(10000);
        QCOMPARE(codeOf(a.phone->ask(font, {{"step", 0}})), QStringLiteral("ack"));
        QCOMPARE(w->fontPercent(), 100);
        for (int i = 0; i < 3; ++i) QCOMPARE(codeOf(a.phone->ask(font, {{"step", -1}})), QStringLiteral("ack"));
        QCOMPARE(w->fontPercent(), 70);
        const QJsonObject atTheEnd = a.phone->ask(font, {{"step", -1}});   // accepted, and nothing to tell
        QCOMPARE(codeOf(atTheEnd), QStringLiteral("ack"));
        QVERIFY(!payloadOf(atTheEnd).contains(QStringLiteral("rev")));
        w->setAccepting(false);
        QCOMPARE(codeOf(a.phone->ask(font, {{"step", 1}})), QStringLiteral("busy"));
        QCOMPARE(w->fontPercent(), 70);
        QVERIFY(a.phone->schemaErrors.isEmpty() && b.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// Ruling 901: the prayer as the wall's own buttons choose it.
    void thePrayerIsChosenForTheOpenTrackerOnly() {
        Wall w;
        const Paired a = pair(w);
        const Paired b = pair(w);
        const QString select = QStringLiteral("tracker.selectPrayer");
        const auto now = [&] { return w->state().tracker().snapshot(); };
        const auto before = now();
        QCOMPARE(codeOf(a.phone->ask(select, {{"prayer", "fajr"}})), QStringLiteral("tracker_closed"));
        QVERIFY(now() == before);
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.open"))), QStringLiteral("ack"));
        b.phone->waitFor(QStringLiteral("state.tracker"));
        b.phone->inbox.clear();
        const QJsonObject chosen = a.phone->ask(select, {{"prayer", "maghrib"}});
        QCOMPARE(codeOf(chosen), QStringLiteral("ack"));
        const QJsonObject push = b.phone->waitFor(QStringLiteral("state.tracker"));
        QCOMPARE(push.value(QStringLiteral("rev")).toDouble(), payloadOf(chosen).value(QStringLiteral("rev")).toDouble(-1));
        QCOMPARE(push.value(QStringLiteral("tracker"))[QStringLiteral("prayer")].toString(), QStringLiteral("maghrib"));
        QCOMPARE(push.value(QStringLiteral("tracker"))[QStringLiteral("rakahs")].toInt(), 3);
        // the same prayer again: accepted, and the count stays where the prayer has come to
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("tracker.next"))), QStringLiteral("ack"));
        QCOMPARE(now().rakah, 2);
        const QJsonObject again = a.phone->ask(select, {{"prayer", "maghrib"}});
        QCOMPARE(codeOf(again), QStringLiteral("ack"));
        QVERIFY(!payloadOf(again).contains(QStringLiteral("rev")));
        QCOMPARE(now().rakah, 2);
        for (const QJsonObject& payload : {QJsonObject{{"prayer", "sunrise"}}, QJsonObject{{"prayer", QJsonValue(QJsonValue::Null)}}, QJsonObject{}}) {
            const QJsonObject refused = a.phone->ask(select, payload);
            QCOMPARE(codeOf(refused), QStringLiteral("invalid_payload"));
            QCOMPARE(payloadOf(refused).value(QStringLiteral("field")).toString(), QStringLiteral("prayer"));
        }
        QCOMPARE(now().rakah, 2);
        QCOMPARE(codeOf(a.phone->ask(select, {{"prayer", "fajr"}})), QStringLiteral("ack"));
        QCOMPARE(now().rakahs, 2);
        QCOMPARE(now().rakah, 1);
        QVERIFY(b.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// Ruling 901: an imam is chosen from the wall's list and nowhere else; a name from a phone is never stored.
    void anImamIsANameOfTheWallsListOrNone() {
        GatedFileOps disk;
        Wall w(RemoteLimits(), &disk);
        const Paired p = pair(w);
        const QString ahmad = QStringLiteral("الشيخ أحمد"), sayyid = QStringLiteral("السيد محمد"), longest(config::kMaxImamName, QChar(0x0627));
        const QStringList list = {ahmad, sayyid, longest};
        QVERIFY(w->config().update([&](config::Config& c) { c.imamList = list; }).ok());
        const auto set = [&](const QString& name) {
            w->advance(10000);   // the settings' bucket refills
            return p.phone->ask(QStringLiteral("tracker.setImam"), {{"name", name}});
        };
        const auto mosque = [&] { return payloadOf(p.phone->ask(QStringLiteral("state.get"))).value(QStringLiteral("dashboard"))[QStringLiteral("mosque")].toObject(); };
        QStringList sent;
        for (const QJsonValue& name : mosque().value(QStringLiteral("imamListAr")).toArray()) sent << name.toString();
        QCOMPARE(sent, list);

        for (const QString& name : list) {   // the tracker is closed: the choice is a setting
            const QJsonObject reply = set(name);
            QCOMPARE(codeOf(reply), QStringLiteral("ack"));
            QVERIFY(payloadOf(reply).contains(QStringLiteral("rev")));
            QCOMPARE(w->config().config().imamName, name);
            QCOMPARE(mosque().value(QStringLiteral("imamNameAr")).toString(), name);   // whole, so the phone finds it in the list
        }
        const QJsonObject again = set(longest);
        QCOMPARE(codeOf(again), QStringLiteral("ack"));
        QVERIFY(!payloadOf(again).contains(QStringLiteral("rev")));
        QCOMPARE(codeOf(set(sayyid)), QStringLiteral("ack"));
        for (const QString& name : {QStringLiteral("غريب"), ahmad + QLatin1Char(' '), ahmad.left(5)}) {
            QCOMPARE(codeOf(set(name)), QStringLiteral("not_found"));
            QCOMPARE(w->config().config().imamName, sayyid);
        }
        for (const QString& name : {longest + QChar(0x0627), QStringLiteral("أحمد\n"), QStringLiteral("   ")}) {
            const QJsonObject refused = set(name);
            QCOMPARE(codeOf(refused), QStringLiteral("invalid_payload"));
            QCOMPARE(payloadOf(refused).value(QStringLiteral("field")).toString(), QStringLiteral("name"));
        }
        // it cannot be saved: the phone is told, and the saved choice stays for the wall and the phones
        disk.target = QStringLiteral("/config.json");
        disk.failWith = storage::kErrTransient;
        QCOMPARE(codeOf(set(ahmad)), QStringLiteral("busy"));
        disk.failWith = storage::kErrNoSpace;
        QCOMPARE(codeOf(set(ahmad)), QStringLiteral("internal"));
        disk.failWith = nullptr;
        QCOMPARE(w->config().config().imamName, sayyid);
        QCOMPARE(mosque().value(QStringLiteral("imamNameAr")).toString(), sayyid);
        QCOMPARE(w->config().config().imamList, list);
        w->setAccepting(false);
        QCOMPARE(codeOf(set(ahmad)), QStringLiteral("busy"));
        w->setAccepting(true);
        QCOMPARE(codeOf(set(QString())), QStringLiteral("ack"));   // none
        QCOMPARE(w->config().config().imamName, QString());
        QVERIFY(p.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    void library() {
        Wall w;
        const Paired p = pair(w);
        const QJsonObject first = payloadOf(p.phone->ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 60}}));
        QCOMPARE(first.value(QStringLiteral("items")).toArray().size(), 60);
        QCOMPARE(first.value(QStringLiteral("total")).toInt(), 73);  // the hidden one is not counted
        const QJsonObject rest = payloadOf(p.phone->ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 60}, {"limit", 60}}));
        QCOMPARE(rest.value(QStringLiteral("items")).toArray().size(), 13);
        const QJsonObject found = payloadOf(p.phone->ask(QStringLiteral("library.search"), {{"query", "كميل"}, {"offset", 0}, {"limit", 10}}));
        QCOMPARE(found.value(QStringLiteral("items")).toArray().size(), 1);
        OK_OUTGOING(w);
    }

    void settings() {
        Wall w;
        const Paired p = pair(w);
        const auto text = QStringLiteral("محاضرة الليلة");
        p.phone->inbox.clear();
        const QJsonObject r = p.phone->ask(QStringLiteral("announcement.set"), {{"text", QStringLiteral("  ") + text + QLatin1Char(' ')}, {"enabled", true}});
        QCOMPARE(codeOf(r), QStringLiteral("ack"));
        QCOMPARE(w->config().config().announcementText, text);
        QVERIFY(w->config().config().features.announcementBanner);
        const QJsonObject push = p.phone->waitFor(QStringLiteral("state.dashboard"));
        QCOMPARE(push.value(QStringLiteral("dashboard"))[QStringLiteral("announcement")][QStringLiteral("text")].toString(), text);
        QCOMPARE(push.value(QStringLiteral("rev")).toDouble(), payloadOf(r).value(QStringLiteral("rev")).toDouble());
        QCOMPARE(p.phone->types().first(), QStringLiteral("ack"));

        w->advance(10000);
        const HijriMonth month = *w->currentHijriMonth();
        const QJsonObject now{{"year", month.year}, {"month", month.month}};
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("hijri.correction.set"), {{"delta", 1}, {"forMonth", now}})), QStringLiteral("ack"));
        QCOMPARE(w->config().config().hijriCorrection->deltaDays, 1);
        const QJsonObject other{{"year", month.year}, {"month", month.month % 12 + 1}};
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("hijri.correction.set"), {{"delta", -1}, {"forMonth", other}})), QStringLiteral("conflict"));
        QCOMPARE(w->config().config().hijriCorrection->deltaDays, 1);

        w->advance(10000);
        const QJsonArray cities = payloadOf(p.phone->ask(QStringLiteral("location.searchCities"), {{"query", "كربلاء"}, {"limit", 5}})).value(QStringLiteral("items")).toArray();
        QVERIFY(!cities.isEmpty());
        const int karbala = cities.first()[QStringLiteral("cityId")].toInt();
        const QJsonObject far = p.phone->ask(QStringLiteral("location.setCity"), {{"cityId", karbala}});
        QCOMPARE(codeOf(far), QStringLiteral("confirm_required"));
        // from wherever this build's defaults put the mosque (the region profile, rulings 180-186), not a fixed city
        const config::Location& from = w->config().config().location;
        const double expected = greatCircleKm(from.lat, from.lng, cities.first()[QStringLiteral("lat")].toDouble(), cities.first()[QStringLiteral("lng")].toDouble());
        QVERIFY2(expected > 50, qPrintable(QString::number(expected)));   // otherwise no confirmation would be asked: pick another city
        const double km = payloadOf(far).value(QStringLiteral("distanceKm")).toDouble();
        QVERIFY2(std::abs(km - expected) < 0.2, qPrintable(QStringLiteral("%1 vs %2").arg(km).arg(expected)));
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("location.setCity"), {{"cityId", karbala}, {"confirmFar", true}})), QStringLiteral("ack"));
        QCOMPARE(w->config().config().locationSource, QStringLiteral("phone"));
        QCOMPARE(payloadOf(p.phone->ask(QStringLiteral("state.get"))).value(QStringLiteral("dashboard"))[QStringLiteral("location")][QStringLiteral("cityId")].toInt(), karbala);
        w->advance(10000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("location.setCity"), {{"cityId", 1}})), QStringLiteral("not_found"));
        const QJsonObject coords = p.phone->ask(QStringLiteral("location.setCoords"), {{"lat", 35.6892}, {"lng", 51.389}, {"source", "manual"}, {"confirmFar", true}});
        QCOMPARE(codeOf(coords), QStringLiteral("ack"));
        QCOMPARE(payloadOf(coords).value(QStringLiteral("outcome")).toString(), QStringLiteral("wall_confirm"));   // README 4.4: the wall asks first
        QVERIFY(w->server().confirmLocationProposal(w->server().locationProposal()->id).value());
        QCOMPARE(w->config().config().zone, QStringLiteral("Asia/Tehran"));
        OK_OUTGOING(w);
    }

    /// X1 (ruling 442): the wall stores an announcement of at most 240 UTF-16 units (QString::size, as the config counts), while the schema counts
    /// code points. The shared vectors say which texts are acked and which are refused with the field; the numbers in them are checked here
    /// with Qt's own counting, so the file cannot drift from the device's way of counting.
    void announcementLengthFollowsTheSharedVectors() {
        Wall w;
        const Paired p = pair(w);
        const QJsonObject section = protocolVectors().value(QStringLiteral("announcement")).toObject();
        const QJsonArray vectors = section.value(QStringLiteral("vectors")).toArray();
        QVERIFY(vectors.size() >= 8);
        const int limit = section.value(QStringLiteral("maxUtf16Units")).toInt();
        QCOMPARE(limit, 240);
        for (const QJsonValue& value : vectors) {
            const QJsonObject v = value.toObject();
            const QString name = v.value(QStringLiteral("name")).toString();
            const QString text = expandParts(v.value(QStringLiteral("parts")).toArray());
            QVERIFY2(text.size() == v.value(QStringLiteral("utf16Units")).toInt(), qPrintable(name));
            QVERIFY2(text.toUcs4().size() == v.value(QStringLiteral("codePoints")).toInt(), qPrintable(name));
            w->advance(10000);   // settings' bucket (7.2) and the bad-message window (S12) refill on the wall's clock
            const QJsonObject reply = p.phone->ask(QStringLiteral("announcement.set"), {{"text", text}, {"enabled", true}});
            const QString expected = v.value(QStringLiteral("reply")).toString();
            QVERIFY2(codeOf(reply) == expected, qPrintable(name + QStringLiteral(": ") + codeOf(reply)));
            if (expected == QLatin1String("ack")) {
                QCOMPARE(w->config().config().announcementText, text);
                QVERIFY2(w->config().config().announcementText.size() <= limit, qPrintable(name));
            } else {
                QCOMPARE(payloadOf(reply).value(QStringLiteral("field")).toString(), QStringLiteral("text"));
            }
        }
        QVERIFY(p.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// X2 (ruling 442): the point (0, 0) is never kept by the wall (core/config validLatLng). A phone that proposes it is refused at once with a
    /// validation code and the field, nothing is shown to the operator, and no `location.decided` follows; before this the proposal was acked
    /// `wall_confirm`, and the operator's «نعم» ended as `failed` with code `internal`. Every other point, as the shared vectors say, is asked.
    void theNullIslandPointIsRefusedWherePhoneProposesIt() {
        Wall w;
        const Paired p = pair(w);
        const QJsonArray vectors = protocolVectors().value(QStringLiteral("coordinates")).toObject().value(QStringLiteral("vectors")).toArray();
        QVERIFY(vectors.size() >= 5);
        for (const QJsonValue& value : vectors) {
            const QJsonObject v = value.toObject();
            const QString name = v.value(QStringLiteral("name")).toString();
            w->advance(10000);   // settings' bucket (7.2) refills on the wall's clock
            const std::optional<LocationProposalView> before = w->server().locationProposal();
            const QJsonObject reply = p.phone->ask(QStringLiteral("location.setCoords"),
                                                   {{"lat", v.value(QStringLiteral("lat")).toDouble()}, {"lng", v.value(QStringLiteral("lng")).toDouble()}, {"source", "manual"}, {"confirmFar", true}});
            const QString expected = v.value(QStringLiteral("reply")).toString();
            QVERIFY2(codeOf(reply) == expected, qPrintable(name + QStringLiteral(": ") + codeOf(reply)));
            const std::optional<LocationProposalView> after = w->server().locationProposal();
            if (expected == QLatin1String("ack")) {
                QCOMPARE(payloadOf(reply).value(QStringLiteral("outcome")).toString(), QStringLiteral("wall_confirm"));
                QVERIFY2(after.has_value(), qPrintable(name));
            } else {
                QCOMPARE(payloadOf(reply).value(QStringLiteral("field")).toString(), v.value(QStringLiteral("field")).toString());
                QCOMPARE(after.has_value(), before.has_value());   // nothing new is asked at the wall
                if (before) QCOMPARE(after->id, before->id);
            }
        }
        QVERIFY(p.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// Plan 3 of 1.0.2 and README 4.4: the city list becomes ready while a phone is at work, and its dashboard (location.cityId null, then the city's id)
    /// is pushed at that moment, and any other dashboard may come at any moment too. The protocol promises nothing about what arrives between the ack of
    /// location.setCoords and location.decided, except that the dashboard the decision itself caused comes after it (S14). Forced here: busy, the list
    /// becomes ready (a dashboard), the retry is acked "wall_confirm", another dashboard comes (the list's answer changed), then the key press.
    void aDashboardMayComeBetweenTheAckAndTheDecision() {
        LateCities cities;
        Wall w(RemoteLimits(), nullptr, &cities);
        const Paired p = pair(w);
        const config::Config before = w->config().config();
        const QJsonObject point{{"lat", before.location.lat + 0.01}, {"lng", before.location.lng}, {"source", "manual"}, {"nameAr", "مسجد الحي"}};
        const auto dashboards = [&] {
            QVector<QJsonObject> out;
            for (const QJsonObject& m : p.phone->inbox)
                if (m.value(QStringLiteral("type")) == QLatin1String("state.dashboard")) out.append(m.value(QStringLiteral("payload")).toObject().value(QStringLiteral("dashboard")).toObject());
            return out;
        };
        const auto cityOf = [](const QJsonObject& d) { return d.value(QStringLiteral("location")).toObject().value(QStringLiteral("cityId")); };
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        p.phone->inbox.clear();
        // No w->advance() here: the clock stays where it is, so no dashboard can come from the time of day; the burst of 2 of setCoords' bucket covers both asks.

        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("location.setCoords"), point)), QStringLiteral("busy"));   // the list is still being read
        QCOMPARE(dashboards().size(), 0);                                                                     // and no dashboard has come

        cities.isReady = true;                  // the read ended between the command and its retry ...
        w->server().refreshDashboard();         // ... and the app (PhoneRemote's setOnReady) asks the server to push the dashboard
        QVERIFY(QTest::qWaitFor([&] { return dashboards().size() == 1; }, 5000));
        QCOMPARE(cityOf(dashboards().first()).toInt(), 777);
        w->server().refreshDashboard();         // asking again, or loading again, with nothing changed: nothing is sent
        QTest::qWait(150);
        QCOMPARE(dashboards().size(), 1);

        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), point)), QStringLiteral("wall_confirm"));
        cities.cityId = 778;                    // between the ack and the decision: another dashboard (the list's answer changed)
        w->server().refreshDashboard();
        QVERIFY(QTest::qWaitFor([&] { return dashboards().size() == 2; }, 5000));
        QCOMPARE(cityOf(dashboards().last()).toInt(), 778);
        QVERIFY(p.phone->received(QStringLiteral("location.decided")) == 0);   // still waiting for the wall

        const auto view = w->server().locationProposal();
        QVERIFY(view);
        const auto kept = w->server().confirmLocationProposal(view->id);
        QVERIFY(kept.ok() && kept.value());
        QVERIFY(QTest::qWaitFor([&] { return p.phone->received(QStringLiteral("location.decided")) == 1 && dashboards().size() == 3; }, 5000));
        QCOMPARE(p.phone->waitFor(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("confirmed"));
        // the order on the wire: the dashboards of the list come before, the one the decision caused comes after the outcome (S14)
        const QStringList types = p.phone->types();
        const int ack = types.indexOf(QStringLiteral("ack")), decided = types.indexOf(QStringLiteral("location.decided"));
        QVERIFY(ack >= 0 && decided > ack);
        QCOMPARE(types.mid(ack), (QStringList{QStringLiteral("ack"), QStringLiteral("state.dashboard"), QStringLiteral("location.decided"), QStringLiteral("state.dashboard")}));
        QCOMPARE(dashboards().last().value(QStringLiteral("location")).toObject().value(QStringLiteral("lat")).toDouble(), before.location.lat + 0.01);
        QVERIFY(p.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// The list becoming ready pushes a dashboard only when the wall's place really is a city (location.cityId changes from null to its id): for a place that is
    /// no city the dashboard is the same and nothing is sent (the fingerprint in AppState::dashboardChanged).
    void theListBecomingReadyPushesNothingWhenTheWallIsNoCity() {
        LateCities cities;
        cities.exact = false;
        Wall w(RemoteLimits(), nullptr, &cities);
        const Paired p = pair(w);
        p.phone->inbox.clear();
        cities.isReady = true;
        w->server().refreshDashboard();
        QTest::qWait(200);
        QCOMPARE(p.phone->received(QStringLiteral("state.dashboard")), 0);
        cities.exact = true;   // the same list, now at the wall's own point: that is a change
        w->server().refreshDashboard();
        QVERIFY(QTest::qWaitFor([&] { return p.phone->received(QStringLiteral("state.dashboard")) == 1; }, 5000));
        QCOMPARE(p.phone->waitFor(QStringLiteral("state.dashboard")).value(QStringLiteral("dashboard"))[QStringLiteral("location")][QStringLiteral("cityId")].toInt(), 777);
    }

    /// Phase 7 rulings 193 and 200-202 (README 4.4): typed coordinates wait for a key press at the wall; the phone hears "wall_confirm" and
    /// then the outcome; a newer one replaces it; a decline or expiry quiets that device (and only it) for 60 s.
    void coordinatesWaitForTheWall() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف المؤذن"));
        const Paired other = pair(w);
        const config::Config before = w->config().config();
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        const auto near = [&](double dLat) {   // a point 1-2 km from the mosque: no 50 km question
            return QJsonObject{{"lat", before.location.lat + dLat}, {"lng", before.location.lng}, {"source", "manual"}, {"nameAr", "مسجد الحي"}};
        };
        int proposals = 0;
        connect(&w->server(), &RemoteServer::locationProposalChanged, this, [&] { ++proposals; });

        const QJsonObject asked = p.phone->ask(QStringLiteral("location.setCoords"), near(0.01));
        QCOMPARE(codeOf(asked), QStringLiteral("ack"));
        QCOMPARE(outcome(asked), QStringLiteral("wall_confirm"));
        QVERIFY(!payloadOf(asked).contains(QStringLiteral("rev")));
        QCOMPARE(proposals, 1);
        const auto view = w->server().locationProposal();
        QVERIFY(view);
        QCOMPARE(view->deviceId, p.deviceId);
        QCOMPARE(view->deviceName, QStringLiteral("هاتف المؤذن"));
        QCOMPARE(view->nameAr, QStringLiteral("مسجد الحي"));
        QCOMPARE(view->lat, before.location.lat + 0.01);
        QVERIFY(!view->zone.isEmpty());
        QVERIFY2(view->expiresInMs > 55000 && view->expiresInMs <= 60000, qPrintable(QString::number(view->expiresInMs)));
        w->advance(30000);
        QCOMPARE(w->config().config().location.lat, before.location.lat);   // nothing saved by the phone alone
        QCOMPARE(w->config().config().locationSource, before.locationSource);
        QVERIFY(w->server().locationProposal()->expiresInMs <= 30000);

        // The key press: saved as the phone's, the phone hears "confirmed" and then the new dashboard; the other phone hears no outcome.
        p.phone->inbox.clear();
        const auto kept = w->server().confirmLocationProposal(view->id);
        QVERIFY(kept.ok() && kept.value());
        QVERIFY(!w->server().locationProposal());
        QCOMPARE(w->config().config().location.lat, before.location.lat + 0.01);
        QCOMPARE(w->config().config().location.name, QStringLiteral("مسجد الحي"));
        QCOMPARE(w->config().config().locationSource, QStringLiteral("phone"));
        QCOMPARE(p.phone->waitFor(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("confirmed"));
        QCOMPARE(p.phone->waitFor(QStringLiteral("state.dashboard")).value(QStringLiteral("dashboard"))[QStringLiteral("location")][QStringLiteral("lat")].toDouble(),
                 before.location.lat + 0.01);
        // README 4.4 promises nothing about what else arrives between the ack and location.decided: a dashboard pushed earlier (the clock moved 30 s a
        // moment ago) may still be on its way and is read here. The server's own order is kept (S14): nothing but dashboards before the outcome, and the
        // dashboard the key press caused (the new place) after it.
        const QStringList seen = p.phone->types();
        const int decidedAt = seen.indexOf(QStringLiteral("location.decided"));
        QVERIFY(decidedAt >= 0);
        for (int i = 0; i < decidedAt; ++i) QCOMPARE(seen.at(i), QStringLiteral("state.dashboard"));
        int newPlaceAt = -1;
        for (int i = 0; i < p.phone->inbox.size(); ++i) {
            const QJsonObject& m = p.phone->inbox.at(i);
            if (m.value(QStringLiteral("type")) == QLatin1String("state.dashboard") &&
                qFuzzyCompare(m.value(QStringLiteral("payload")).toObject().value(QStringLiteral("dashboard")).toObject().value(QStringLiteral("location")).toObject().value(QStringLiteral("lat")).toDouble(), before.location.lat + 0.01)) {
                newPlaceAt = i;
                break;
            }
        }
        QVERIFY2(newPlaceAt > decidedAt, "the dashboard that the key press caused must come after the outcome");
        const auto again = w->server().confirmLocationProposal(view->id);   // a second press after it ended changes nothing
        QVERIFY(again.ok() && !again.value());

        // A newer proposal, from any device, replaces the pending one; the first device hears "replaced".
        w->advance(10000);
        p.phone->inbox.clear();
        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), near(0.02))), QStringLiteral("wall_confirm"));
        const quint64 first = w->server().locationProposal()->id;
        QCOMPARE(outcome(other.phone->ask(QStringLiteral("location.setCoords"), near(0.015))), QStringLiteral("wall_confirm"));
        QCOMPARE(p.phone->waitFor(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("replaced"));
        QCOMPARE(w->server().locationProposal()->deviceId, other.deviceId);
        QVERIFY(!w->server().confirmLocationProposal(first).value());   // the replaced one cannot be kept
        w->server().declineLocationProposal(first);
        QVERIFY(w->server().locationProposal());

        // A decline: nothing saved, "declined", and that device is quiet for 60 s; the other device is not.
        const double savedLat = w->config().config().location.lat;
        w->server().declineLocationProposal(w->server().locationProposal()->id);
        QVERIFY(!w->server().locationProposal());
        QCOMPARE(other.phone->waitFor(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("declined"));
        QCOMPARE(w->config().config().location.lat, savedLat);
        w->advance(10000);
        const QJsonObject quiet = other.phone->ask(QStringLiteral("location.setCoords"), near(0.03));
        QCOMPARE(codeOf(quiet), QStringLiteral("ack"));
        QCOMPARE(outcome(quiet), QStringLiteral("suppressed"));
        QVERIFY(!w->server().locationProposal());
        p.phone->inbox.clear();
        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), near(0.03))), QStringLiteral("wall_confirm"));

        // Sixty seconds unanswered: "expired", nothing saved, and that device quiet for 60 s more.
        w->advance(60000);
        QVERIFY(!w->server().locationProposal());
        QCOMPARE(p.phone->waitFor(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("expired"));
        QCOMPARE(w->config().config().location.lat, savedLat);
        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), near(0.03))), QStringLiteral("suppressed"));
        w->advance(60000);
        QCOMPARE(outcome(other.phone->ask(QStringLiteral("location.setCoords"), near(0.03))), QStringLiteral("wall_confirm"));

        // A device removed at the wall takes its pending prompt with it.
        QVERIFY(w->secrets().revokeDevice(other.deviceId).ok());
        QVERIFY(!w->server().locationProposal());
        QVERIFY(p.phone->schemaErrors.isEmpty());
        QVERIFY(other.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// Security review of ruling 202: re-sending cannot keep the prompt on the wall. Any replacement keeps the first proposal's 60 s; at the
    /// deadline it expires and the phone holding it is quiet for 60 s. Two phones taking turns end within the same 60 s.
    void reSendingNeverKeepsThePromptUp() {
        Wall w;
        const Paired p = pair(w);
        const Paired other = pair(w);
        const config::Location from = w->config().config().location;
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        const auto point = [&](int i) { return QJsonObject{{"lat", from.lat + 0.001 * i}, {"lng", from.lng}, {"source", "manual"}}; };
        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), point(1))), QStringLiteral("wall_confirm"));
        qint64 elapsed = 0;
        // a storm: a new point every 2 s (within the 1/s rate limit) for 50 s; the margin is for the real time the server's clock also counts
        for (int i = 2; elapsed + 2000 <= 50000; ++i) {
            w->advance(2000);
            elapsed += 2000;
            QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), point(i))), QStringLiteral("wall_confirm"));
            const auto v = w->server().locationProposal();
            QVERIFY(v);
            QCOMPARE(v->lat, from.lat + 0.001 * i);   // the newest point is the one shown
            QVERIFY2(v->expiresInMs <= 60000 - elapsed, qPrintable(QStringLiteral("%1 left after %2").arg(v->expiresInMs).arg(elapsed)));
        }
        p.phone->inbox.clear();
        w->advance(60000 - elapsed);   // the first point's deadline
        QVERIFY(!w->server().locationProposal());
        QCOMPARE(p.phone->waitFor(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("expired"));
        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), point(99))), QStringLiteral("suppressed"));
        QVERIFY(!w->server().locationProposal());
        QCOMPARE(w->config().config().location.lat, from.lat);

        // two phones taking turns: every replacement keeps the first deadline, and the chain ends within 60 s
        w->advance(60000);
        QCOMPARE(outcome(p.phone->ask(QStringLiteral("location.setCoords"), point(1))), QStringLiteral("wall_confirm"));
        elapsed = 0;
        for (int i = 2; elapsed + 2000 <= 50000; ++i) {
            w->advance(2000);
            elapsed += 2000;
            const Paired& who = i % 2 == 0 ? other : p;
            QCOMPARE(outcome(who.phone->ask(QStringLiteral("location.setCoords"), point(i))), QStringLiteral("wall_confirm"));
            const auto v = w->server().locationProposal();
            QVERIFY(v);
            QCOMPARE(v->deviceId, who.deviceId);
            QVERIFY2(v->expiresInMs <= 60000 - elapsed, qPrintable(QStringLiteral("%1 left after %2").arg(v->expiresInMs).arg(elapsed)));
        }
        const QString holder = w->server().locationProposal()->deviceId;
        w->advance(60000 - elapsed);
        QVERIFY(!w->server().locationProposal());
        const Paired& last = holder == p.deviceId ? p : other;
        const Paired& earlier = holder == p.deviceId ? other : p;
        QCOMPARE(outcome(last.phone->ask(QStringLiteral("location.setCoords"), point(98))), QStringLiteral("suppressed"));
        // CR-2d: every phone of the chain is quiet, not only the last one, so the other cannot bring the question straight back
        QCOMPARE(outcome(earlier.phone->ask(QStringLiteral("location.setCoords"), point(97))), QStringLiteral("suppressed"));
        QVERIFY(!w->server().locationProposal());
        w->advance(60000);
        QCOMPARE(outcome(earlier.phone->ask(QStringLiteral("location.setCoords"), point(96))), QStringLiteral("wall_confirm"));
        QVERIFY(p.phone->schemaErrors.isEmpty());
        QVERIFY(other.phone->schemaErrors.isEmpty());
        OK_OUTGOING(w);
    }

    /// The operator said yes but the settings file is locked: "failed" with busy, nothing saved, the prompt is over.
    void aKeptPointThatCannotBeSaved() {
        GatedFileOps disk;
        Wall w(RemoteLimits(), &disk);
        const Paired p = pair(w);
        const config::Location from = w->config().config().location;
        QCOMPARE(payloadOf(p.phone->ask(QStringLiteral("location.setCoords"), {{"lat", from.lat + 0.01}, {"lng", from.lng}, {"source", "manual"}})).value(QStringLiteral("outcome")).toString(),
                 QStringLiteral("wall_confirm"));
        disk.target = QStringLiteral("/config.json");
        disk.failWith = storage::kErrTransient;
        const auto kept = w->server().confirmLocationProposal(w->server().locationProposal()->id);
        QVERIFY(!kept.ok());
        QCOMPARE(QString::fromStdString(kept.error().code), QString::fromLatin1(storage::kErrTransient));
        QVERIFY(!w->server().locationProposal());
        const QJsonObject d = p.phone->waitFor(QStringLiteral("location.decided"));
        QCOMPARE(d.value(QStringLiteral("outcome")).toString(), QStringLiteral("failed"));
        QCOMPARE(d.value(QStringLiteral("code")).toString(), QStringLiteral("busy"));
        QCOMPARE(w->config().config().location.lat, from.lat);
        OK_OUTGOING(w);
    }

    void busyWall() {
        Wall w;
        const Paired p = pair(w);
        w->setAccepting(false);
        const qint64 rev = w->state().rev();
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("tracker.open"))), QStringLiteral("busy"));
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("announcement.set"), {{"text", "x"}})), QStringLiteral("busy"));
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", 1800000000000.0}})), QStringLiteral("busy"));
        QCOMPARE(w->state().rev(), rev);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 1}})), QStringLiteral("library.result"));
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("state.get"))), QStringLiteral("state.snapshot"));
        QVERIFY(p.phone->waitFor(QStringLiteral("state.snapshot")).contains(QStringLiteral("rev")));
    }

    /// Ruling 142: an update armed or the app exiting: every mutating command is refused with the catalogue's reason; reads still answer.
    void restartingWall() {
        Wall w;
        const Paired p = pair(w);
        w->setRestarting(true);
        const qint64 rev = w->state().rev();
        for (const auto& [type, payload] : {std::pair<QString, QJsonObject>{QStringLiteral("tracker.open"), {}}, {QStringLiteral("announcement.set"), {{"text", "x"}}}}) {
            const QJsonObject e = payloadOf(p.phone->ask(type, payload));
            QCOMPARE(e.value(QStringLiteral("code")).toString(), QStringLiteral("busy"));
            QCOMPARE(e.value(QStringLiteral("reason")).toString(), QStringLiteral("restarting"));
            QCOMPARE(e.value(QStringLiteral("messageAr")).toString(), errors::describe(std::string("update.restarting")).title);
        }
        QCOMPARE(w->state().rev(), rev);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("state.get"))), QStringLiteral("state.snapshot"));
    }

    // Phase 7: config.json held by another program is "busy" for the phone, a full disk is a fault; neither changes the wall, and the
    // UI thread (the server runs on it) waits 250 ms at most.
    void lockedConfigIsBusy() {
        GatedFileOps disk;
        Wall w(RemoteLimits(), &disk);
        const Paired p = pair(w);
        const QString before = w->config().config().announcementText;
        disk.target = QStringLiteral("/config.json");
        disk.failWith = storage::kErrTransient;
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("announcement.set"), {{"text", "x"}})), QStringLiteral("busy"));
        QVERIFY2(disk.pausedMs > 0 && disk.pausedMs <= 250, qPrintable(QString::number(disk.pausedMs)));
        QCOMPARE(w->config().config().announcementText, before);
        disk.failWith = storage::kErrNoSpace;
        w->advance(10000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("announcement.set"), {{"text", "x"}})), QStringLiteral("internal"));
        disk.failWith = nullptr;
        w->advance(10000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("announcement.set"), {{"text", "x"}})), QStringLiteral("ack"));
        OK_OUTGOING(w);
    }

    void timeSync() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        const auto sync = [&](qint64 offset) {
            w->advance(10000);  // one per ten seconds
            return p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + offset)}});
        };
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        QCOMPARE(outcome(sync(60000)), QStringLiteral("ignored"));
        QVERIFY(!w->server().timeProposal());
        const QJsonObject early = p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", 1767225600000.0}});
        QCOMPARE(codeOf(early), QStringLiteral("rate_limited"));
        w->advance(10000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", 1767225600000.0}})), QStringLiteral("time_too_early"));

        // A key press at the wall applies it, and the phones see the new time.
        const QJsonObject asked = sync(3600000);
        QCOMPARE(outcome(asked), QStringLiteral("wall_confirm"));
        QVERIFY(qAbs(payloadOf(asked).value(QStringLiteral("offsetMs")).toDouble() - 3600000) < 3000);
        QVERIFY(w->server().timeProposal());
        QCOMPARE(w->server().timeProposal()->deviceName, QStringLiteral("هاتف الوقت"));
        const qint64 before = w->timeSource().read().utc.ms;
        w->advance(20000);
        QVERIFY(qAbs(w->timeSource().read().utc.ms - before - 20000) < 3000);  // nothing applied by itself
        p.phone->inbox.clear();
        QVERIFY(w->server().confirmTimeProposal(w->server().timeProposal()->id).ok());
        QVERIFY(qAbs(w->timeSource().read().utc.ms - before - 20000 - 3600000) < 5000);
        QVERIFY(!p.phone->waitFor(QStringLiteral("state.dashboard")).isEmpty());
        QVERIFY(!w->server().timeProposal());

        // A newer proposal replaces the pending one; a decline silences the panel for ten minutes, from any device.
        QCOMPARE(outcome(sync(3600000)), QStringLiteral("wall_confirm"));
        const quint64 firstId = w->server().timeProposal()->id;
        QCOMPARE(outcome(sync(7200000)), QStringLiteral("wall_confirm"));
        const quint64 secondId = w->server().timeProposal()->id;
        QVERIFY(secondId != firstId);
        QVERIFY(!w->server().confirmTimeProposal(firstId).ok());
        w->server().declineTimeProposal(firstId);
        QVERIFY(w->server().timeProposal());
        w->server().declineTimeProposal(secondId);
        QVERIFY(!w->server().timeProposal());
        QCOMPARE(outcome(sync(3600000)), QStringLiteral("suppressed"));
        QVERIFY(!w->server().timeProposal());
        w->advance(600000);
        // More than sixty seconds without a key press count as a decline (valid through 60 s inclusive, ruling 564: the exact boundary has its own test).
        QCOMPARE(outcome(sync(3600000)), QStringLiteral("wall_confirm"));
        w->advance(60001);
        QVERIFY(!w->server().timeProposal());
        QCOMPARE(outcome(sync(3600000)), QStringLiteral("suppressed"));
        OK_OUTGOING(w);
    }

    /// Ruling 554: the life of a phone's time question is core/time's number, taken from there. A shipped build cannot differ (the default is
    /// initialised from it); this fails the day somebody writes the number again, or hands the server another one in the options.
    void theLifeOfATimeQuestionIsCoreTimesNumber() {
        QCOMPARE(qint64(RemoteLimits().timeConfirmMs), mithnah::time::TimeSource::kProposalLifetimeMs);
        QCOMPARE(qint64(RemoteOptions().limits.timeConfirmMs), mithnah::time::TimeSource::kProposalLifetimeMs);
    }

    /// Ruling 554: every timer of a time proposal runs on the monotonic clock, never on the OS clock, which is what a proposal corrects. With a proposal
    /// pending Windows' clock is set a day forward and a day back: the wall's question and core/time's agree (they share one clock), the question is
    /// neither ended nor prolonged, and a confirmation inside the minute gives the phone's time wherever the OS clock went.
    void settingTheOsClockNeitherEndsNorProlongsATimeProposal() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        const auto sync = [&](qint64 offset) {
            w->advance(10000);
            return p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + offset)}});
        };
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        const qint64 day = 86400000;
        for (const qint64 jump : {day, -day}) {
            QCOMPARE(outcome(sync(3600000)), QStringLiteral("wall_confirm"));
            QVERIFY(w->server().timeProposal());
            QVERIFY(w->timeSource().hasPendingProposal());
            const qint64 shown = w->server().timeProposal()->proposedUtc.ms;
            const qint64 left = w->server().timeProposal()->expiresInMs;

            w->advanceOsClock(jump);                                         // somebody sets Windows' clock; no time passes
            QVERIFY(w->server().timeProposal());                              // not ended ...
            QVERIFY(w->timeSource().hasPendingProposal());                    // ... and both sides still agree
            QVERIFY(qAbs(w->server().timeProposal()->proposedUtc.ms - shown) < 3000);       // the time the panel shows did not jump with the OS clock
            QVERIFY(w->server().timeProposal()->expiresInMs > left - 3000);   // not prolonged, not shortened

            w->advance(30000);                                               // half a minute passes (both clocks)
            QVERIFY(w->server().timeProposal() && w->timeSource().hasPendingProposal());
            QVERIFY(w->server().timeProposal()->expiresInMs < left - 29000 && w->server().timeProposal()->expiresInMs > 0);

            // inside the minute a confirmation gives the phone's time, plus the time that passed
            const qint64 phoneNow = w->server().timeProposal()->proposedUtc.ms;
            QVERIFY(w->server().confirmTimeProposal(w->server().timeProposal()->id).ok());
            QVERIFY(qAbs(w->timeSource().read().utc.ms - phoneNow) < 5000);
            QVERIFY(!w->server().timeProposal() && !w->timeSource().hasPendingProposal());
        }

        // After the minute both end together, whichever way the OS clock was set meanwhile.
        for (const qint64 jump : {day, -day}) {
            QCOMPARE(outcome(sync(3600000)), QStringLiteral("wall_confirm"));
            w->advanceOsClock(jump);
            w->advance(61000);
            QVERIFY(!w->server().timeProposal());
            QVERIFY(!w->timeSource().hasPendingProposal());
            w->advance(600000);   // out of the quiet window the expiry started
        }
        OK_OUTGOING(w);
    }

    /// Ruling 564: valid through 60 s inclusive. The server expires a proposal when its age is more than 60 000 ms, as core/time does: at exactly 60 000
    /// a confirmation still gives the phone's time; one millisecond later the question is gone on both sides. The monotonic clock is held still so the
    /// test lands on the millisecond.
    void aTimeProposalIsValidThroughSixtySecondsInclusive() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        const auto propose = [&] {
            w->advance(10000);
            w->freezeMonotonic();   // now the question's age is exactly what advance() adds
            const QJsonObject r = p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + 3600000)}});
            return outcome(r);
        };

        // exactly 60 000 ms: still valid, on the server and in core/time, and confirming gives the phone's time
        QCOMPARE(propose(), QStringLiteral("wall_confirm"));
        w->advance(59999);
        QVERIFY(w->server().timeProposal() && w->timeSource().hasPendingProposal());
        w->advance(1);
        QVERIFY(w->server().timeProposal());
        QVERIFY(w->timeSource().hasPendingProposal());
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(0));
        const qint64 phoneNow = w->server().timeProposal()->proposedUtc.ms;
        QVERIFY(w->server().confirmTimeProposal(w->server().timeProposal()->id).ok());
        QVERIFY(qAbs(w->timeSource().read().utc.ms - phoneNow) < 3000);
        QVERIFY(!w->server().timeProposal() && !w->timeSource().hasPendingProposal());

        // 60 001 ms: gone on both sides, and a confirmation is refused
        w->thawMonotonic();
        QCOMPARE(propose(), QStringLiteral("wall_confirm"));
        const quint64 id = w->server().timeProposal()->id;
        w->advance(60001);
        QVERIFY(!w->server().timeProposal());
        QVERIFY(!w->timeSource().hasPendingProposal());
        QVERIFY(!w->server().confirmTimeProposal(id).ok());
        w->thawMonotonic();
        OK_OUTGOING(w);
    }

    /// The slot of the proposal's one-shot timer (73ad4b1, N4 of the Phase 1 review). A timer that fires early (Qt rounds a coarse interval) must not expire the question:
    /// it re-arms for what is left. Past the minute (age > 60 000 ms) it does expire it, on both sides, with no tick() to help.
    void theProposalTimerAsksTheAgeBeforeItExpires() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        const auto propose = [&] {
            w->advance(10000);
            w->freezeMonotonic();   // the question's age is exactly what advance() adds
            const QJsonObject r = p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + 3600000)}});
            return payloadOf(r).value(QStringLiteral("outcome")).toString();
        };
        QCOMPARE(propose(), QStringLiteral("wall_confirm"));
        QVERIFY(w->server().timeProposalTimerRemainingMs() > 0);   // armed by the proposal

        // fired at age 30 000: nothing expires, both sides still hold the question, and the timer is running again for the rest (about 30 s)
        w->advance(30000);
        w->server().onTimeProposalTimer();
        QVERIFY(w->server().timeProposal());
        QVERIFY(w->timeSource().hasPendingProposal());
        QVERIFY(w->server().timeProposalTimerRemainingMs() > 25000 && w->server().timeProposalTimerRemainingMs() <= 30001);

        // fired at exactly 60 000: still inside the inclusive minute
        w->advance(30000);
        w->server().onTimeProposalTimer();
        QVERIFY(w->server().timeProposal());
        QVERIFY(w->timeSource().hasPendingProposal());
        QVERIFY(w->server().timeProposalTimerRemainingMs() >= 0);   // asked again a millisecond later (a slow runner may read 0; an inactive timer reads -1)

        // past the minute: the slot itself expires it (no tick() in between), on both sides
        w->thawMonotonic();
        QTest::qSleep(20);   // real time passes, and no event loop runs: the re-armed timer has not fired, nothing else expired the question
        QVERIFY(w->server().timeProposal());
        w->server().onTimeProposalTimer();
        QVERIFY(!w->server().timeProposal());
        QVERIFY(!w->timeSource().hasPendingProposal());
        w->thawMonotonic();
        OK_OUTGOING(w);
    }

    /// Ruling 564 (ii): an ackOnly question (the phone agreed with a time in Doubt) whose shown time has moved 2 minutes or more from the phone's
    /// answers time.proposal_expired when confirmed, and nothing is changed: Windows' clock was set between the question and the key press.
    void anAckOnlyQuestionWhoseShownTimeMovedIsExpiredNotConfirmed() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        w->advance(10000);
        w->timeStore().setLastSeen(common::plusMs(w->timeSource().read().utc, 3600000));   // the wall's time is in Doubt
        const QJsonObject r = p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + 60000)}});
        QCOMPARE(payloadOf(r).value(QStringLiteral("outcome")).toString(), QStringLiteral("wall_confirm"));
        QVERIFY(w->server().timeProposal()->ackOnly);
        const quint64 id = w->server().timeProposal()->id;
        w->advanceOsClock(10 * 60000);                                    // Windows is set ten minutes forward: the time shown is no longer the phone's
        LogCapture log;
        const common::Status st = w->server().confirmTimeProposal(id);
        QVERIFY(!st.ok());
        QCOMPARE(QString::fromStdString(st.error().code), QStringLiteral("time.proposal_expired"));
        QVERIFY(!w->server().timeProposal());                              // the question ended
        QVERIFY(!w->timeSource().hasPendingProposal());
        QCOMPARE(log.count(QStringLiteral("event=time.acknowledged")), 0);
        QCOMPARE(log.count(QStringLiteral("event=time.confirmed")), 0);
        OK_OUTGOING(w);
    }

    /// Review note N4 of step 1: a pending proposal is replaced as a whole. An ackOnly question replaced by an ordinary one (from the same phone, or from another
    /// phone) leaves nothing of the ackOnly behind: the new one is not ackOnly, belongs to its own phone, and confirming it moves the clock and is logged
    /// `time.confirmed`, never `time.acknowledged`.
    void aReplacedAckOnlyQuestionLeavesNoStaleAckOnly() {
        Wall w;
        const Paired a = pair(w, QStringLiteral("هاتف أ"));
        const Paired b = pair(w, QStringLiteral("هاتف ب"));
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        const auto ask = [&](const Paired& phone, qint64 offset) {
            w->advance(10000);   // one time.sync per ten seconds, per device
            return outcome(phone.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + offset)}}));
        };
        const auto putInDoubt = [&] { w->timeStore().setLastSeen(common::plusMs(w->timeSource().read().utc, 3600000)); };
        for (const bool otherPhone : {false, true}) {
            putInDoubt();
            QCOMPARE(ask(a, 60000), QStringLiteral("wall_confirm"));          // a phone that agrees with a time in Doubt: ackOnly
            QVERIFY(w->server().timeProposal()->ackOnly);
            const quint64 firstId = w->server().timeProposal()->id;
            QCOMPARE(ask(otherPhone ? b : a, 3600000), QStringLiteral("wall_confirm"));   // replaced by an ordinary one (an hour off)
            const auto replaced = w->server().timeProposal();
            QVERIFY(replaced);
            QVERIFY(replaced->id != firstId);
            QVERIFY(!replaced->ackOnly);
            QCOMPARE(replaced->deviceName, otherPhone ? QStringLiteral("هاتف ب") : QStringLiteral("هاتف أ"));
            QVERIFY(qAbs(replaced->offsetMs - 3600000) < 3000);
            LogCapture log;
            const qint64 before = w->timeSource().read().utc.ms;
            QVERIFY(w->server().confirmTimeProposal(replaced->id).ok());
            QVERIFY(qAbs(w->timeSource().read().utc.ms - before - 3600000) < 5000);   // the clock moved: an ordinary proposal, not an acknowledgement
            QCOMPARE(log.count(QStringLiteral("event=time.confirmed")), 1);
            QCOMPARE(log.count(QStringLiteral("event=time.acknowledged")), 0);
            QVERIFY(!w->server().timeProposal());
        }
        OK_OUTGOING(w);
    }

    /// Ruling 544 (README 4.3): under 2 minutes the reply is `ignored` unless the wall's time is in Doubt; then it asks at the wall, and the pending
    /// proposal says it is ackOnly (ruling 545): confirming it moves no clock, and is logged as `time.acknowledged`, never `time.confirmed`.
    /// A confirmation of a phone time that does move the clock is still `time.confirmed`. The proposal and the quiet windows follow core/time.
    void aTimeInDoubtAsksEvenWhenThePhoneAgrees() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        const auto sync = [&](qint64 offset) {
            w->advance(10000);
            return p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + offset)}});
        };
        const auto outcome = [](const QJsonObject& r) { return payloadOf(r).value(QStringLiteral("outcome")).toString(); };
        LogCapture log;

        // Not in Doubt: a small difference is ignored, as before.
        QCOMPARE(w->timeSource().read().warnings, unsigned(mithnah::time::kTimeWarningNone));
        QCOMPARE(outcome(sync(60000)), QStringLiteral("ignored"));
        QVERIFY(!w->server().timeProposal());

        // In Doubt (the clock is earlier than the last time the wall saw): the same phone time asks, and the proposal is ackOnly.
        w->timeStore().setLastSeen(common::plusMs(w->timeSource().read().utc, 3600000));
        QVERIFY((w->timeSource().read().warnings & mithnah::time::kTimeWarningBeforeLastSeen) != 0);
        const QJsonObject asked = sync(60000);
        QCOMPARE(outcome(asked), QStringLiteral("wall_confirm"));
        QVERIFY(qAbs(payloadOf(asked).value(QStringLiteral("offsetMs")).toDouble() - 60000) < 3000);
        QVERIFY(w->server().timeProposal());
        QVERIFY(w->server().timeProposal()->ackOnly);
        const qint64 before = w->timeSource().read().utc.ms;
        const qint64 correction = w->timeSource().read().correctionMs;
        p.phone->inbox.clear();
        QVERIFY(w->server().confirmTimeProposal(w->server().timeProposal()->id).ok());
        QVERIFY(qAbs(w->timeSource().read().utc.ms - before) < 3000);   // the clock did not move
        QCOMPARE(w->timeSource().read().correctionMs, correction);
        QCOMPARE(w->timeSource().read().warnings, unsigned(mithnah::time::kTimeWarningNone));   // the doubt ended
        QVERIFY(!p.phone->waitFor(QStringLiteral("state.dashboard")).isEmpty());        // and the phones are told
        QCOMPARE(log.count(QStringLiteral("event=time.acknowledged")), 1);
        QCOMPARE(log.count(QStringLiteral("event=time.confirmed")), 0);
        QCOMPARE(outcome(sync(60000)), QStringLiteral("ignored"));                     // not in Doubt any more

        // A phone time that does move the clock is a plain proposal, logged as before.
        QCOMPARE(outcome(sync(3600000)), QStringLiteral("wall_confirm"));
        QVERIFY(!w->server().timeProposal()->ackOnly);
        QVERIFY(w->server().confirmTimeProposal(w->server().timeProposal()->id).ok());
        QCOMPARE(log.count(QStringLiteral("event=time.confirmed")), 1);
        QCOMPARE(log.count(QStringLiteral("event=time.acknowledged")), 1);

        // Declined while in Doubt: the quiet window is a minute, not ten (README 4.3).
        w->timeStore().setLastSeen(common::plusMs(w->timeSource().read().utc, 3600000));
        QCOMPARE(outcome(sync(60000)), QStringLiteral("wall_confirm"));
        w->server().declineTimeProposal(w->server().timeProposal()->id);
        QVERIFY(!w->server().timeProposal());
        QCOMPARE(outcome(sync(60000)), QStringLiteral("suppressed"));   // 10 s later: quiet, at a small offset too
        w->advance(61000);
        QCOMPARE(outcome(sync(60000)), QStringLiteral("wall_confirm"));
        OK_OUTGOING(w);   // every reply, small offsets included, fits the relaxed schema
    }

    /// Ruling 727: the operator confirmed the clock in the settings while a phone's question was pending, which drops it in core/time. The key press on
    /// the question left on the wall is refused, and it ends the question at once instead of leaving it answerable for the rest of the minute.
    void aQuestionAnsweredInTheSettingsEndsAtTheKeyPress() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        w->advance(10000);
        const QJsonObject r = p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + 3600000)}});
        QCOMPARE(payloadOf(r).value(QStringLiteral("outcome")).toString(), QStringLiteral("wall_confirm"));
        QVERIFY(w->server().timeProposal());
        const quint64 id = w->server().timeProposal()->id;
        QVERIFY(w->timeSource().acknowledgeClock().ok());                  // the settings' "the time is right"
        QVERIFY(!w->timeSource().hasPendingProposal());
        const qint64 correction = w->timeSource().read().correctionMs;
        LogCapture log;
        const common::Status st = w->server().confirmTimeProposal(id);
        QVERIFY(!st.ok());
        QCOMPARE(QString::fromStdString(st.error().code), QStringLiteral("time.no_pending_proposal"));
        QVERIFY(!w->server().timeProposal());                              // ended, not left for up to 60 s
        QCOMPARE(w->server().timeProposalTimerRemainingMs(), -1);
        QCOMPARE(w->timeSource().read().correctionMs, correction);         // and nothing was applied
        QCOMPARE(log.count(QStringLiteral("event=time.confirmed")), 0);
        OK_OUTGOING(w);
    }

    /// Ruling 728: a later proposal takes the pending one's place and keeps its deadline. The second one, at 50 s, is shown with its own time and the 10 s
    /// that are left; it can be confirmed inside them, lapses at 60 s from the first, and a key press after that is refused even when no timer has run yet.
    /// The monotonic clock is held still, so every age is exact.
    void aLaterTimeProposalKeepsTheFirstOnesDeadline() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        qint64 sent = 0;
        const auto ask = [&](qint64 offset) {
            sent = w->timeSource().read().utc.ms + offset;
            return payloadOf(p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(sent)}})).value(QStringLiteral("outcome")).toString();
        };
        const auto firstThenSecondAtFifty = [&] {
            w->advance(10000);   // one time.sync per ten seconds
            w->freezeMonotonic();
            if (ask(3600000) != QStringLiteral("wall_confirm")) return false;
            w->advance(50000);
            return ask(7200000) == QStringLiteral("wall_confirm");
        };

        // taken over in place: the newer time, running from its own arrival, with what is left of the first one's minute
        QVERIFY(firstThenSecondAtFifty());
        QVERIFY(w->server().timeProposal());
        QCOMPARE(qint64(w->server().timeProposal()->proposedUtc.ms), sent);
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(10000));
        QVERIFY(w->server().timeProposalTimerRemainingMs() > 0 && w->server().timeProposalTimerRemainingMs() <= 10001);
        // confirmed at 55 s: the second phone time, plus the 5 s since it arrived
        w->advance(5000);
        QCOMPARE(qint64(w->server().timeProposal()->proposedUtc.ms), sent + 5000);
        QVERIFY(w->server().confirmTimeProposal(w->server().timeProposal()->id).ok());
        QVERIFY(qAbs(w->timeSource().read().utc.ms - (sent + 5000)) < 3000);
        QVERIFY(!w->server().timeProposal());

        // not answered: valid through 60 s from the first, gone a millisecond later on both sides, and quiet after that
        QVERIFY(firstThenSecondAtFifty());
        w->advance(10000);
        QVERIFY(w->server().timeProposal());
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(0));
        w->advance(1);
        QVERIFY(!w->server().timeProposal());
        QVERIFY(!w->timeSource().hasPendingProposal());
        w->advance(10000);
        QCOMPARE(ask(3600000), QStringLiteral("suppressed"));
        w->advance(600000);

        // the key press comes after the minute and before the timer: refused, nothing applied, and the question is over on both sides
        QVERIFY(firstThenSecondAtFifty());
        w->advance(10000);
        QVERIFY(w->server().timeProposal());
        const quint64 id = w->server().timeProposal()->id;
        const qint64 correction = w->timeSource().read().correctionMs;
        w->thawMonotonic();
        QTest::qSleep(20);   // real time passes, and no event loop runs: nothing has expired the question yet
        QVERIFY(w->server().timeProposal());
        const common::Status late = w->server().confirmTimeProposal(id);
        QVERIFY(!late.ok());
        QCOMPARE(QString::fromStdString(late.error().code), QStringLiteral("time.proposal_expired"));
        QCOMPARE(w->timeSource().read().correctionMs, correction);
        QVERIFY(!w->server().timeProposal() && !w->timeSource().hasPendingProposal());
        OK_OUTGOING(w);
    }

    /// Ruling 728: a proposal every 30 s, from two phones taking turns, does not keep the question on the wall past the first one's minute.
    void aProposalEveryThirtySecondsDoesNotHoldThePanel() {
        Wall w;
        const Paired a = pair(w, QStringLiteral("هاتف أ"));
        const Paired b = pair(w, QStringLiteral("هاتف ب"));
        const auto ask = [&](const Paired& phone) {
            return payloadOf(phone.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + 3600000)}}))
                .value(QStringLiteral("outcome")).toString();
        };
        w->advance(10000);
        w->freezeMonotonic();
        QCOMPARE(ask(a), QStringLiteral("wall_confirm"));
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(60000));
        w->advance(30000);
        QCOMPARE(ask(b), QStringLiteral("wall_confirm"));
        QCOMPARE(w->server().timeProposal()->deviceName, QStringLiteral("هاتف ب"));
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(30000));
        w->advance(30000);
        QCOMPARE(ask(a), QStringLiteral("wall_confirm"));   // the last moment of the minute
        QVERIFY(w->server().timeProposal());
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(0));
        w->advance(1);
        QVERIFY(!w->server().timeProposal());
        QVERIFY(!w->timeSource().hasPendingProposal());
        for (const Paired* phone : {&b, &a}) {
            w->advance(30000);
            QCOMPARE(ask(*phone), QStringLiteral("suppressed"));
            QVERIFY(!w->server().timeProposal());
        }
        w->thawMonotonic();
        OK_OUTGOING(w);
    }

    /// The other side of ruling 728: a question answered in the settings is over, so the next proposal is a first one and has its own minute.
    void aProposalAfterAnAnswerInTheSettingsHasItsOwnMinute() {
        Wall w;
        const Paired p = pair(w, QStringLiteral("هاتف الوقت"));
        const auto ask = [&] {
            return payloadOf(p.phone->ask(QStringLiteral("time.sync"), {{"phoneUtcMs", double(w->timeSource().read().utc.ms + 3600000)}}))
                .value(QStringLiteral("outcome")).toString();
        };
        w->advance(10000);
        w->freezeMonotonic();
        QCOMPARE(ask(), QStringLiteral("wall_confirm"));
        w->advance(50000);
        QVERIFY(w->timeSource().acknowledgeClock().ok());
        QCOMPARE(ask(), QStringLiteral("wall_confirm"));
        QVERIFY(w->server().timeProposal());
        QCOMPARE(w->server().timeProposal()->expiresInMs, qint64(60000));
        w->thawMonotonic();
        OK_OUTGOING(w);
    }

    void afterAuthRefusals() {
        Wall w;
        const Paired p = pair(w);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("auth.resume"), {{"deviceToken", p.token}})), QStringLiteral("already_authenticated"));
        for (const QString& t : wallOnlyTypes()) {
            w->advance(1000);
            QCOMPARE(codeOf(p.phone->ask(t)), QStringLiteral("wall_only"));
        }
        w->advance(120000);
        QCOMPARE(codeOf(p.phone->ask(QStringLiteral("no.such"))), QStringLiteral("unknown_type"));
        const QJsonObject bad = p.phone->ask(QStringLiteral("slideshow.goto"), {{"page", -1}});
        QCOMPARE(codeOf(bad), QStringLiteral("invalid_payload"));
        QCOMPARE(payloadOf(bad).value(QStringLiteral("field")).toString(), QStringLiteral("page"));
        // S12: the tenth bad message within a minute closes the connection.
        for (int i = 0; i < 7; ++i) QCOMPARE(codeOf(p.phone->ask(QStringLiteral("no.such"))), QStringLiteral("unknown_type"));
        QVERIFY(!p.phone->closed);
        p.phone->sendRaw(QStringLiteral("{"));
        QVERIFY(p.phone->waitClosed());
        QCOMPARE(p.phone->code(), 4400);
        // unsupported_version ends it at once.
        const auto again = resume(w, p.token);
        again->sendRaw(QStringLiteral(R"({"v":2,"type":"state.get","id":"v","payload":{}})"));
        QVERIFY(again->waitClosed());
        QCOMPARE(again->code(), 4400);
        QCOMPARE(codeOf(again->replyTo(QStringLiteral("v"))), QStringLiteral("unsupported_version"));
        OK_OUTGOING(w);
    }

    void rateLimits() {
        Wall w;
        const Paired p = pair(w);
        w->advance(5000);
        int limited = 0;
        QElapsedTimer asking;
        asking.start();
        for (int i = 0; i < 8; ++i) limited += codeOf(p.phone->ask(QStringLiteral("library.search"), {{"query", "دعاء"}, {"offset", 0}, {"limit", 1}})) == QLatin1String("rate_limited") ? 1 : 0;
        // Burst 5, so 3 of 8 are refused; the bucket refills in real time (3 a second), which on a slow machine lets more of them through.
        const int refilled = static_cast<int>(asking.elapsed() * 3 / 1000) + 1;
        QVERIFY2(limited <= 3 && limited >= 3 - refilled, qPrintable(QStringLiteral("%1 limited, up to %2 refilled").arg(limited).arg(refilled)));
        QVERIFY2(limited >= 1 || asking.elapsed() >= 600, "nothing was limited");
        const qint64 rev = w->state().rev();
        w->advance(5000);
        p.phone->inbox.clear();
        for (int i = 0; i < 60; ++i) p.phone->send(QStringLiteral("tracker.setRakahs"), {{"rakahs", i % 2 == 0 ? 2 : 3}});
        QVERIFY(QTest::qWaitFor([&] { return p.phone->received(QStringLiteral("ack")) + p.phone->received(QStringLiteral("error")) >= 60; }, kWaitMs));
        QVERIFY(p.phone->received(QStringLiteral("ack")) >= 20);
        QVERIFY(p.phone->received(QStringLiteral("ack")) <= 40);  // burst 20 plus 10 per second of real time
        qint64 changes = 0;  // an ack without `rev` is a command that changed nothing
        for (const QJsonObject& m : p.phone->inbox) changes += m.value(QStringLiteral("type")) == QLatin1String("ack") && payloadOf(m).contains(QStringLiteral("rev")) ? 1 : 0;
        QCOMPARE(w->state().rev() - rev, changes);  // a refused one did nothing
        QVERIFY(!p.phone->closed);
        for (int i = 0; i < 200; ++i) p.phone->send(QStringLiteral("state.get"));
        QVERIFY(p.phone->waitClosed());
        QCOMPARE(p.phone->code(), 4429);
        OK_OUTGOING(w);
    }

    void revokedOnTheWall() {
        Wall w;
        const Paired a = pair(w);
        const auto second = resume(w, a.token);
        const Paired other = pair(w);
        // A command that is already on its way when the device goes must not run.
        a.phone->send(QStringLiteral("tracker.open"));
        QVERIFY(w->secrets().revokeDevice(a.deviceId).ok());
        QCOMPARE(w->server().connectedDevices(), QSet<QString>{other.deviceId});  // same turn
        for (Phone* p : {a.phone.get(), second.get()}) {
            QVERIFY(p->waitClosed());
            QCOMPARE(p->code(), 4403);
            QCOMPARE(p->waitFor(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("revoked"));
        }
        QVERIFY(!w->state().tracker().snapshot().open);
        QVERIFY(!other.phone->closed);
        QJsonObject r;
        resume(w, a.token, &r);
        QCOMPARE(codeOf(r), QStringLiteral("auth_failed"));
        OK_OUTGOING(w);
    }

    void deviceForget() {
        Wall w;
        const Paired a = pair(w);
        const auto second = resume(w, a.token);
        a.phone->inbox.clear();
        QCOMPARE(codeOf(a.phone->ask(QStringLiteral("device.forget"))), QStringLiteral("ack"));
        for (Phone* p : {a.phone.get(), second.get()}) {
            QVERIFY(p->waitClosed());
            QCOMPARE(p->code(), 4403);
            QCOMPARE(p->waitFor(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("forgotten"));
        }
        QCOMPARE(a.phone->types(), (QStringList{"ack", "session.closing"}));
        QVERIFY(w->secrets().devices().isEmpty());
        OK_OUTGOING(w);
    }

    /// README 3.3 "Connection capacity": replaced, evicted, server_full.
    void capacity() {
        Wall w;
        std::vector<Paired> d;
        for (int i = 0; i < 4; ++i) d.push_back(pair(w, QStringLiteral("هاتف %1").arg(i + 1)));
        std::vector<std::unique_ptr<Phone>> extra;
        for (int i = 0; i < 4; ++i) extra.push_back(resume(w, d.at(i).token));
        QCOMPARE(w->server().stats().authOk, quint64(8));

        // The same device a third time: its oldest goes.
        const auto third = resume(w, d.at(0).token);
        QVERIFY(d.at(0).phone->waitClosed());
        QCOMPARE(d.at(0).phone->code(), 4409);
        QCOMPARE(d.at(0).phone->waitFor(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("replaced"));
        QVERIFY(!extra.at(0)->closed);

        // A new device while nobody is idle: refused, and nothing is consumed.
        w->server().openPairing();
        const QString token = w->server().pairing().token;
        Phone newcomer(w.url());
        QVERIFY(newcomer.connected());
        const QJsonObject full = newcomer.ask(QStringLiteral("auth.pair"), {{"method", "qr"}, {"pairToken", token}, {"deviceName", "جديد"}});
        QCOMPARE(codeOf(full), QStringLiteral("server_full"));
        QVERIFY(payloadOf(full).value(QStringLiteral("retryAfterSec")).toInt() >= 1);
        QVERIFY(newcomer.waitClosed());
        QCOMPARE(newcomer.code(), 4503);
        QCOMPARE(w->server().pairing().token, token);
        QCOMPARE(w->secrets().devices().size(), 4);

        // After a minute all are idle except device 2's first connection: the tie goes to the device whose oldest idle connection was
        // accepted first (device 3), and that connection is the one evicted.
        w->advance(59000);
        (void)d.at(1).phone->ask(QStringLiteral("state.get"));
        w->advance(2000);
        const Paired fifth = pair(w, QStringLiteral("جديد"));
        QVERIFY(!fifth.token.isEmpty());
        QVERIFY(d.at(2).phone->waitClosed());
        QCOMPARE(d.at(2).phone->code(), 4409);
        QCOMPARE(d.at(2).phone->waitFor(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("evicted"));
        QVERIFY(!d.at(1).phone->closed && !extra.at(1)->closed && !extra.at(2)->closed);
        OK_OUTGOING(w);
    }

    // Decision 6: a ninth phone takes the place of the least recently used one, the wall is told which, and nothing is lost on a wrong try.
    void ninthDeviceEvictsTheLeastRecentlyUsed() {
        Wall w;
        std::vector<Paired> d;
        for (int i = 0; i < security::kMaxDevices; ++i) d.push_back(pair(w, QStringLiteral("هاتف %1").arg(i)));
        QCOMPARE(w->secrets().devices().size(), security::kMaxDevices);
        QSignalSpy evicted(&w->server(), &RemoteServer::deviceEvicted);
        QSignalSpy paired(&w->server(), &RemoteServer::devicePaired);
        if (!w->server().pairing().open) w->server().openPairing();
        {  // a wrong code evicts nobody
            Phone p(w.url());
            QVERIFY(p.connected());
            QCOMPARE(codeOf(p.ask(QStringLiteral("auth.pair"), {{"method", "code"}, {"code", wrongFor(w->server().pairing().code)}, {"deviceName", "x"}})), QStringLiteral("auth_failed"));
            QCOMPARE(w->secrets().devices().size(), security::kMaxDevices);
            QCOMPARE(evicted.count(), 0);
        }
        // All eight are connected (8 connections, the cap): the first paired goes, its connection makes the room.
        const Paired ninth = pair(w, QStringLiteral("التاسع"));
        QVERIFY(!ninth.token.isEmpty());
        QVERIFY(d[0].phone->waitClosed());
        QCOMPARE(d[0].phone->code(), 4403);
        QCOMPARE(d[0].phone->waitFor(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("revoked"));
        QCOMPARE(evicted.count(), 1);
        QCOMPARE(evicted.at(0).at(0).toString(), d[0].deviceId);
        QCOMPARE(evicted.at(0).at(1).toString(), QStringLiteral("هاتف 0"));
        QCOMPARE(paired.count(), 1);
        for (int i = 1; i < security::kMaxDevices; ++i) QVERIFY(!d[static_cast<size_t>(i)].phone->closed);
        QJsonObject reply;
        resume(w, d[0].token, &reply);
        QCOMPARE(codeOf(reply), QStringLiteral("auth_failed"));
        // A phone that is not connected goes before one that is, though it was used later.
        d[5].phone->socket().close();
        QVERIFY(QTest::qWaitFor([&] { return !w->server().connectedDevices().contains(d[5].deviceId); }, kWaitMs));
        QVERIFY(!pair(w, QStringLiteral("العاشر")).token.isEmpty());
        QCOMPARE(evicted.count(), 2);
        QCOMPARE(evicted.at(1).at(0).toString(), d[5].deviceId);
        QVERIFY(!d[1].phone->closed);
        OK_OUTGOING(w);
    }

#ifdef Q_OS_LINUX
    // One accept() that fails (the process is out of handles for a moment) made Qt stop listening for good.
    void listenerSurvivesAnAcceptError() {
        Wall w;
        const auto ask = [&](int fd) {
            const QByteArray get = "GET / HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(w->server().port()) + "\r\n\r\n";
            return ::send(fd, get.constData(), static_cast<size_t>(get.size()), MSG_NOSIGNAL) == get.size();
        };
        const auto answered = [](int fd) {
            char buffer[64] = {};
            return QTest::qWaitFor([&] { return ::recv(fd, buffer, sizeof buffer - 1, MSG_DONTWAIT) > 0; }, 3000) && QByteArray(buffer).startsWith("HTTP/1.1 200");
        };
        QTest::qWait(50);
        const int first = dial(w->server().port());
        const int second = dial(w->server().port());
        QVERIFY(first >= 0 && second >= 0);
        const int spare = ::dup(first);  // the lowest free descriptor
        ::close(spare);
        struct rlimit old = {};
        QCOMPARE(::getrlimit(RLIMIT_NOFILE, &old), 0);
        struct rlimit none = old;
        none.rlim_cur = static_cast<rlim_t>(spare);
        QCOMPARE(::setrlimit(RLIMIT_NOFILE, &none), 0);
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 500) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        const quint64 accepted = w->server().stats().accepted;
        QCOMPARE(::setrlimit(RLIMIT_NOFILE, &old), 0);
        QCOMPARE(accepted, quint64(0));  // the failure really happened
        QVERIFY(ask(first) && answered(first));
        QVERIFY(ask(second) && answered(second));
        // Later connections are not slowed down by the old error.
        const quint64 errors = w->server().stats().acceptErrors;
        t.restart();
        for (int i = 0; i < 10; ++i) {
            const int fd = dial(w->server().port());
            QVERIFY(fd >= 0 && ask(fd) && answered(fd));
            ::close(fd);
        }
        QVERIFY2(t.elapsed() < 900, qPrintable(QStringLiteral("10 requests took %1 ms").arg(t.elapsed())));
        QVERIFY(errors >= 2 && errors < 20);
        QCOMPARE(w->server().stats().acceptErrors, errors);  // Qt repeats the old error after each of them: it is not a new one
        ::close(first);
        ::close(second);
    }

    // CR-1 B1: connections are taken in slices, so a burst never holds the event loop, and the last slice needs no further client to come.
    void burstIsAcceptedInSlices() {
        Wall w;
        QTest::qWait(50);
        constexpr int kClients = 45;  // below the listen backlog (50), above Qt's own limit of pending connections (30)
        QVector<int> fds;
        for (int i = 0; i < kClients; ++i) fds.append(dial(w->server().port()));
        QVERIFY(!fds.contains(-1));
        quint64 before = w->server().stats().accepted;
        QCOMPARE(before, quint64(0));
        quint64 most = 0;
        QElapsedTimer t;
        t.start();
        while (w->server().stats().accepted < kClients && t.elapsed() < kWaitMs) {
            QCoreApplication::processEvents();  // one turn
            most = qMax(most, w->server().stats().accepted - before);
            before = w->server().stats().accepted;
        }
        QCOMPARE(w->server().stats().accepted, quint64(kClients));
        QVERIFY2(most <= 16, qPrintable(QStringLiteral("%1 connections in one turn").arg(most)));
        for (const int fd : qAsConst(fds)) ::close(fd);
        QTRY_COMPARE(w->server().openConnections(), 0);
    }

    // A slice is waiting in the event queue when the server stops or is deleted: it must find nothing to do.
    void stoppedOrDeletedBetweenTwoSlices() {
        for (const bool deleted : {false, true}) {
            auto w = std::make_unique<Wall>();
            QTest::qWait(50);
            QVector<int> fds;
            for (int i = 0; i < 40; ++i) fds.append(dial((*w)->server().port()));
            QVERIFY(!fds.contains(-1));
            QVERIFY(QTest::qWaitFor([&] { QCoreApplication::processEvents(); return (*w)->server().stats().accepted > 0; }, kWaitMs));
            QVERIFY((*w)->server().stats().accepted < 40);
            if (deleted) {
                w->wall.reset();
                QTest::qWait(50);
            } else {
                const quint64 accepted = (*w)->server().stats().accepted;
                (*w)->server().stop();
                QTest::qWait(50);
                QCOMPARE((*w)->server().stats().accepted, accepted);
                QCOMPARE((*w)->server().openConnections(), 0);
                QVERIFY((*w)->server().start().ok());
                Phone p(w->url());
                QVERIFY(p.connected());
            }
            for (const int fd : qAsConst(fds)) ::close(fd);
        }
    }
#endif

    void preAuthCapPerIp() {
        Wall w;
        std::vector<std::unique_ptr<QTcpSocket>> idle;
        for (int i = 0; i < 4; ++i) {
            idle.push_back(std::make_unique<QTcpSocket>());
            idle.back()->connectToHost(QHostAddress(QHostAddress::LocalHost), w->server().port());
            QVERIFY(QTest::qWaitFor([&] { return idle.back()->state() == QAbstractSocket::ConnectedState; }, kWaitMs));
        }
        QTRY_COMPARE(w->server().stats().accepted, quint64(4));
        Phone fifth(w.url());
        QVERIFY(!fifth.connected());
        QTRY_COMPARE(w->server().stats().refusedPerIp, quint64(1));
        for (const auto& s : idle) QCOMPARE(s->state(), QAbstractSocket::ConnectedState);
        idle.clear();
        QTRY_VERIFY([&] { Phone p(w.url()); return p.connected(); }());
    }

    /// S6: a phone that stops reading costs a bounded amount of memory, pushes are replaced, and when it reads again it ends at the
    /// newest state.
    void coalescedPushes() {
        Wall w;
        const Paired p = pair(w);
        QVERIFY(w->state().openDeck(w->library().open(content::DeckKind::Ziyarah, QStringLiteral("ashura")).value()).applied());
        QTcpSocket raw;
        raw.setReadBufferSize(1024);
        raw.setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, 4096);
        const QByteArray host = "127.0.0.1:" + QByteArray::number(w->server().port());
        raw.connectToHost(QHostAddress(QHostAddress::LocalHost), w->server().port());
        QVERIFY(QTest::qWaitFor([&] { return raw.state() == QAbstractSocket::ConnectedState; }, kWaitMs));
        raw.write("GET /ws HTTP/1.1\r\nHost: " + host + "\r\nOrigin: http://" + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: MDEyMzQ1Njc4OWFiY2RlZg==\r\n\r\n");
        QVERIFY(QTest::qWaitFor([&] { return raw.peek(1024).contains("\r\n\r\n"); }, kWaitMs));
        const QByteArray auth = "{\"v\":1,\"type\":\"auth.resume\",\"id\":\"r\",\"payload\":{\"deviceToken\":\"" + p.token.toLatin1() + "\"}}" + QByteArray(40, ' ');  // over 125 bytes
        QByteArray frame("\x81", 1);
        frame += static_cast<char>(0x80 | 126);
        frame += static_cast<char>(auth.size() >> 8);
        frame += static_cast<char>(auth.size() & 0xFF);
        frame += QByteArray(4, '\0') + auth;  // zero mask
        raw.write(frame);
        QTRY_COMPARE(w->server().stats().authOk, quint64(2));
        constexpr int kChanges = 20000;
        for (int i = 0; i < kChanges; ++i) {
            QVERIFY((i % 2 == 0 ? w->state().slideshowNext() : w->state().slideshowPrev()).applied());
            if (i % 50 == 0) QCoreApplication::processEvents();
        }
        QCOMPARE(w->server().connectedDevices().size(), 1);
        QVERIFY(!p.phone->closed);
        QVERIFY(w->state().slideshowLast().applied());
        const qint64 last = w->state().rev();
        // Read everything now.
        raw.setReadBufferSize(0);
        QByteArray all;
        const QByteArray newest = "\"rev\":" + QByteArray::number(last);
        QVERIFY(QTest::qWaitFor([&] { all += raw.readAll(); return all.contains(newest); }, kWaitMs * 2));
        const int pushes = all.count("state.slideshow");
        QVERIFY2(pushes > 5 && pushes < kChanges / 2, qPrintable(QString::number(pushes)));
        QCOMPARE(raw.state(), QAbstractSocket::ConnectedState);
    }

    void answeringPhoneStays() {
        Wall w(fastTimers());
        const Paired p = pair(w);
        QTest::qWait(600);  // four ping intervals: QWebSocket answers pings (the silent one is in raw_suite.py)
        QVERIFY(!p.phone->closed);
        QCOMPARE(w->server().connectedDevices().size(), 1);
    }

    void addressChange() {
        const QVector<QHostAddress> real = rankPrivateAddresses(localPrivateAddresses());
        if (real.isEmpty()) QSKIP("this machine has no private IPv4 address");
        Wall w;
        QVERIFY(w.url().startsWith(QLatin1String("http://127.0.0.1:")));
        const Paired local = pair(w);
        local.phone->inbox.clear();
        QSignalSpy changed(&w->server(), &RemoteServer::urlChanged);
        w.addresses = {real.first(), QHostAddress(QStringLiteral("8.8.8.8"))};
        w->server().checkAddresses();
        const QString url = QStringLiteral("http://%1:%2/").arg(real.first().toString()).arg(w->server().port());
        QCOMPARE(w.url(), url);
        QCOMPARE(w->server().urls(), QStringList{url});
        QCOMPARE(changed.size(), 1);
        QCOMPARE(local.phone->waitFor(QStringLiteral("state.dashboard")).value(QStringLiteral("dashboard"))[QStringLiteral("connection")][QStringLiteral("url")].toString(), url);
        const auto lan = resume(w, local.token);
        QVERIFY(!lan->closed && lan->received(QStringLiteral("state.snapshot")) == 1);
        // The address goes away: its connections go, loopback stays.
        w.addresses.clear();
        w->server().checkAddresses();
        QVERIFY(lan->waitClosed());
        QVERIFY(!local.phone->closed);
        QCOMPARE(changed.size(), 2);
        OK_OUTGOING(w);
    }

    void portFallback() {
        QTcpServer taken;
        QVERIFY(taken.listen(QHostAddress(QHostAddress::LocalHost), 0));
        if (taken.serverPort() > 65000) QSKIP("no room above this port");
        Wall w;
        w.start(taken.serverPort());
        QVERIFY(w->server().port() > taken.serverPort());
        QVERIFY(w->server().port() < taken.serverPort() + 10);
    }

    void destroyedWithOpenConnections() {
        auto w = std::make_unique<Wall>();
        const Paired p = pair(*w);
        Phone waiting(w->url());
        QVERIFY(waiting.connected());
        waiting.send(QStringLiteral("state.get"));
        w->wall.reset();  // no stop(), no event loop in between
        QVERIFY(p.phone->waitClosed());
        QVERIFY(waiting.waitClosed());
    }
};

QTEST_GUILESS_MAIN(TestRemoteServer)
#include "test_remote_server.moc"
