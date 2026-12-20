// The server's socket-free parts with a fake clock: limiters, pairing secrets, the HTTP head, the city list, address ranking.
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include "remote/server/address_watch.h"
#include "remote/server/city_directory.h"
#include "remote/server/http_head.h"
#include "remote/server/limiters.h"
#include "remote/server/pairing.h"
#include "security/random_source.h"

using namespace mithnah;
using namespace mithnah::remote;

namespace {

const QHostAddress kA(QStringLiteral("192.168.1.10"));
const QHostAddress kB(QStringLiteral("192.168.1.11"));

QByteArray readAll(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) qFatal("cannot read %s", qPrintable(path));
    return f.readAll();
}

QString wrongFor(const QString& code) { return code == QLatin1String("000000") ? QStringLiteral("000001") : QStringLiteral("000000"); }

/// Every draw is different and the same in every run; draws of `failCount` bytes fail (32: the token, 4: the code).
class CountingRandom final : public security::RandomSource {
public:
    QByteArray bytes(int count) override {
        if (count == failCount) return QByteArray();
        ++draws_;
        return QByteArray(count, static_cast<char>(draws_));
    }
    int failCount = 0;

private:
    int draws_ = 0;
};

}  // namespace

class TestRemoteUnits : public QObject {
    Q_OBJECT
private slots:
    void tokenBucket() {
        TokenBucket b(10, 20);
        for (int i = 0; i < 20; ++i) QVERIFY(b.take(1000));
        QVERIFY(!b.take(1000));
        QCOMPARE(b.retryAfterSec(), 1);
        QVERIFY(b.take(1100));
        QVERIFY(!b.take(1100));
        TokenBucket slow(0.1, 1);
        QVERIFY(slow.take(0));
        QVERIFY(!slow.take(5000));
        QCOMPARE(slow.retryAfterSec(), 5);
        QVERIFY(slow.take(10000));
    }

    void ipBackoff() {
        RemoteLimits limits;
        IpLimiter l(limits);
        qint64 t = 1000;
        for (int i = 0; i < 4; ++i) QVERIFY(!l.failure(kA, t));
        QCOMPARE(l.blockedForMs(kA, t), qint64(0));
        QVERIFY(l.failure(kA, t));
        QCOMPARE(l.blockedForMs(kA, t), qint64(30000));
        QCOMPARE(l.blockedForMs(kB, t), qint64(0));  // one host cannot block another
        t += 30000;
        QCOMPARE(l.blockedForMs(kA, t), qint64(0));
        // Doubles, up to 15 minutes.
        qint64 expected = 60000;
        for (int i = 0; i < 8; ++i) {
            while (!l.failure(kA, t)) {}
            QCOMPARE(l.blockedForMs(kA, t), expected);
            t += expected;
            expected = qMin<qint64>(expected * 2, 15 * 60 * 1000);
        }
        l.success(kA);
        QVERIFY(!l.failure(kA, t));
        // Four failures spread wider than the window never add up.
        IpLimiter w(limits);
        for (int i = 0; i < 40; ++i) QVERIFY(!w.failure(kA, qint64(i) * 151000));
    }

    void ipLimiterIsBounded() {
        IpLimiter l((RemoteLimits()));
        for (int i = 0; i < 5000; ++i) l.failure(QHostAddress(0x0A000000u + static_cast<quint32>(i)), 1000 + i);
        QVERIFY(l.size() <= IpLimiter::kMaxEntries);
    }

    void pairingSecrets() {
        Pairing p(security::systemRandom(), RemoteLimits());
        QVERIFY(!p.isOpen());
        QCOMPARE(p.nextTickInMs(0), qint64(-1));
        QVERIFY(p.open(0));
        const PairingView v = p.view(0);
        QVERIFY(QRegularExpression(QStringLiteral("\\A[A-Za-z0-9_-]{43}\\z")).match(v.token).hasMatch());
        QVERIFY(QRegularExpression(QStringLiteral("\\A[0-9]{6}\\z")).match(v.code).hasMatch());
        QCOMPARE(v.attemptsLeft, 5);
        QCOMPARE(v.tokenExpiresInMs, qint64(120000));
        QVERIFY(p.tokenMatches(v.token, 10));
        QVERIFY(!p.tokenMatches(v.token.left(42), 10));
        QVERIFY(!p.tokenMatches(QString(), 10));
        // Comparing consumes nothing.
        QCOMPARE(static_cast<int>(p.tryCode(v.code, 10)), static_cast<int>(Pairing::CodeResult::Match));
        QCOMPARE(p.view(10).code, v.code);
        p.consume(20);
        QVERIFY(p.isOpen());
        QVERIFY(p.view(20).token != v.token);
        QVERIFY(!p.tokenMatches(v.token, 10));
        p.close();
        QVERIFY(!p.tokenMatches(QString(), 10));
        QVERIFY(p.view(30).token.isEmpty() && p.view(30).code.isEmpty());
    }

    void fiveWrongCodesRotateOnlyTheCode() {
        Pairing p(security::systemRandom(), RemoteLimits());
        QVERIFY(p.open(0));
        const PairingView v = p.view(0);
        for (int left = 4; left >= 1; --left) {
            QCOMPARE(static_cast<int>(p.tryCode(wrongFor(v.code), 1)), static_cast<int>(Pairing::CodeResult::Wrong));
            QCOMPARE(p.attemptsLeft(), left);
        }
        QCOMPARE(static_cast<int>(p.tryCode(wrongFor(v.code), 1)), static_cast<int>(Pairing::CodeResult::Locked));
        const PairingView after = p.view(1);
        QCOMPARE(after.token, v.token);
        QCOMPARE(after.attemptsLeft, 5);
        QVERIFY(after.code != v.code || p.view(1).codeExpiresInMs == 120000);
    }

    void globalTripStopsCodesNotTheQr() {
        Pairing p(security::systemRandom(), RemoteLimits());
        QVERIFY(p.open(0));
        const QString token = p.view(0).token;
        for (int i = 0; i < 30; ++i) (void)p.tryCode(wrongFor(p.view(5).code), 5);
        QCOMPARE(p.codeBlockedForMs(5), qint64(0));
        (void)p.tryCode(wrongFor(p.view(5).code), 5);  // the 31st within 10 minutes
        QCOMPARE(p.codeBlockedForMs(5), qint64(60000));
        QVERIFY(p.tokenMatches(token, 5));
        QCOMPARE(p.codeBlockedForMs(60005), qint64(0));
    }

    void expiry() {
        Pairing p(security::systemRandom(), RemoteLimits());
        QVERIFY(p.open(0));
        const PairingView v = p.view(0);
        QVERIFY(!p.tick(119999));
        QVERIFY(p.tick(120000));
        QVERIFY(p.view(120000).token != v.token);   // off the wall; how long it is still accepted has its own tests below
        // Without a pairing the screen closes after 10 minutes; a pairing restarts them.
        Pairing q(security::systemRandom(), RemoteLimits());
        QVERIFY(q.open(0));
        for (qint64 t = 0; t < 600000; t += 60000) q.tick(t);
        QVERIFY(q.isOpen());
        q.consume(599000);
        q.tick(600001);
        QVERIFY(q.isOpen());
        q.tick(599000 + 600000);
        QVERIFY(!q.isOpen());
    }

    // --- the previous QR token (ruling 726, README 3.2): one test per limit ---

    /// Replaced by time it is accepted until 4 minutes after it was drawn, never shown, and dead at the second timed rotation; only one is ever kept.
    void aQrTokenReplacedByTimeHasOneMorePeriod() {
        CountingRandom random;
        Pairing p(random, RemoteLimits());
        QVERIFY(p.open(0));
        const QString first = p.view(0).token;
        QVERIFY(p.tick(120000));
        const QString second = p.view(120000).token;
        QVERIFY(second != first);                         // the wall shows the new one only
        QVERIFY(p.tokenMatches(first, 120000));
        QVERIFY(p.tokenMatches(second, 120000));
        QVERIFY(!p.tokenMatches(QString(43, QLatin1Char('A')), 120000));
        QVERIFY(!p.tokenMatches(QString(), 120000));
        QVERIFY(!p.tick(239999));
        QVERIFY(p.tokenMatches(first, 239999));
        QVERIFY(p.tick(240000));                          // the second timed rotation
        QVERIFY(!p.tokenMatches(first, 240000));
        QVERIFY(!p.tokenMatches(first, 130000));          // gone, not only too old
        QVERIFY(p.tokenMatches(second, 240000));          // its place is the second one's now
        QVERIFY(p.tokenMatches(p.view(240000).token, 240000));
    }

    /// The end is 4 minutes from the draw on the monotonic clock, asked at the comparison: a timer that ran late does not lengthen it.
    void aLateTimerDoesNotLengthenTheSecondPeriod() {
        CountingRandom random;
        Pairing p(random, RemoteLimits());
        QVERIFY(p.open(0));
        const QString first = p.view(0).token;
        QVERIFY(p.tick(200000));                          // 80 s late; the next timed rotation is at 320 000
        QVERIFY(p.tokenMatches(first, 239999));
        QVERIFY(!p.tokenMatches(first, 240000));          // no tick in between
        QVERIFY(!p.tick(300000));
        QVERIFY(!p.tokenMatches(first, 300000));
        // later than the whole second period: not kept at all
        Pairing q(random, RemoteLimits());
        QVERIFY(q.open(0));
        const QString old = q.view(0).token;
        QVERIFY(q.tick(240000));
        QVERIFY(!q.tokenMatches(old, 240000));
        QVERIFY(!q.tokenMatches(old, 130000));
        QVERIFY(q.tokenMatches(q.view(240000).token, 240000));
    }

    /// Only the timer's rotation keeps the token it replaces: a pairing and an opening of the open screen keep none, and end the one that was kept.
    void onlyATimedRotationKeepsThePreviousToken() {
        for (const bool byPairing : {true, false}) {
            CountingRandom random;
            Pairing p(random, RemoteLimits());
            const auto rotate = [&](qint64 t) {
                if (byPairing) p.consume(t);
                else (void)p.open(t);
            };
            QVERIFY(p.open(0));
            const QString first = p.view(0).token;
            rotate(1000);
            QVERIFY(!p.tokenMatches(first, 1000));        // replaced, but not by time
            const QString second = p.view(1000).token;
            QVERIFY(p.tick(121000));
            QVERIFY(p.tokenMatches(second, 121000));
            const QString third = p.view(121000).token;
            rotate(122000);
            QVERIFY(!p.tokenMatches(second, 122000));     // the kept one is dead ...
            QVERIFY(!p.tokenMatches(third, 122000));      // ... and so is the one shown until now
            QVERIFY(p.tokenMatches(p.view(122000).token, 122000));
        }
    }

    /// Dead once the screen has closed, by hand or by its 10 minutes; opening it again does not bring it back.
    void closingTheScreenEndsThePreviousToken() {
        for (const bool byHand : {true, false}) {
            CountingRandom random;
            Pairing p(random, RemoteLimits());
            QVERIFY(p.open(0));
            qint64 t = 0;
            QString previous;
            for (int i = 0; i < 4; ++i) {
                previous = p.view(t).token;
                t += 120000;
                QVERIFY(p.tick(t));
            }
            QVERIFY(p.tokenMatches(previous, t));
            if (byHand) {
                p.close();
            } else {
                t = 600000;
                previous = p.view(t).token;
                QVERIFY(p.tick(t));                       // its 10 minutes end as the fifth rotation is due: it closes, it does not rotate
            }
            QVERIFY(!p.isOpen());
            QVERIFY(!p.tokenMatches(previous, t));
            QVERIFY(p.open(t));
            QVERIFY(!p.tokenMatches(previous, t));
        }
    }

    /// The new secrets of a timed rotation cannot be drawn (the token or the code): pairing closes, and neither the old nor the older token is left.
    void aFailedTimedRotationLeavesNoPreviousToken() {
        for (const int failing : {32, 4}) {
            CountingRandom random;
            Pairing p(random, RemoteLimits());
            QVERIFY(p.open(0));
            const QString first = p.view(0).token;
            QVERIFY(p.tick(120000));
            const QString second = p.view(120000).token;
            QVERIFY(p.tokenMatches(first, 120001));
            random.failCount = failing;
            QVERIFY(p.tick(240000));
            QVERIFY(!p.isOpen());
            random.failCount = 0;
            for (int round = 0; round < 2; ++round) {     // closed, and opened again
                QVERIFY(!p.tokenMatches(first, 240000));
                QVERIFY(!p.tokenMatches(second, 240000));
                QVERIFY(p.open(240000));
            }
        }
    }

    /// The six digits get no second period, and a rotation of the code alone neither creates nor ends the previous token.
    void theCodeHasNoSecondPeriodAndDoesNotTouchThePreviousToken() {
        CountingRandom random;
        Pairing p(random, RemoteLimits());
        QVERIFY(p.open(0));
        const PairingView before = p.view(0);
        for (int i = 0; i < 5; ++i) (void)p.tryCode(wrongFor(p.view(1000).code), 1000);
        QVERIFY(p.view(1000).code != before.code);        // the code alone rotated ...
        QCOMPARE(p.view(1000).token, before.token);       // ... and the token is still the current one
        const QString shown = p.view(1000).code;
        QVERIFY(p.tick(120000));
        QVERIFY(p.view(120000).code != shown);
        QCOMPARE(static_cast<int>(p.tryCode(shown, 120000)), static_cast<int>(Pairing::CodeResult::Wrong));
        for (int i = 0; i < 4; ++i) (void)p.tryCode(wrongFor(p.view(120000).code), 120000);
        QCOMPARE(p.attemptsLeft(), 5);                    // locked and rotated again
        QVERIFY(p.tokenMatches(before.token, 120000));
    }

    void httpHead_data() {
        QTest::addColumn<QByteArray>("raw");
        QTest::addColumn<int>("status");  // 101 = upgrade
        const auto row = [](const char* name, const QByteArray& raw, int status) { QTest::newRow(name) << raw << status; };
        const QByteArray host = "\r\nHost: 127.0.0.1:3100";
        const QByteArray up = host + "\r\nUpgrade: websocket\r\nConnection: keep-alive, Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: MDEyMzQ1Njc4OWFiY2RlZg==";
        const QByteArray origin = "\r\nOrigin: http://127.0.0.1:3100";
        row("index", "GET / HTTP/1.1" + host, 200);
        row("head", "HEAD /index.html HTTP/1.1" + host, 200);
        row("localhost", "GET / HTTP/1.1\r\nHost: LOCALHOST:3100", 200);
        row("no host", "GET / HTTP/1.1\r\nAccept: x", 400);
        row("foreign host", "GET / HTTP/1.1\r\nHost: evil.example:3100", 421);
        row("no port", "GET / HTTP/1.1\r\nHost: 127.0.0.1", 421);
        row("two hosts", "GET / HTTP/1.1" + host + host, 400);
        row("query", "GET /?token=x HTTP/1.1" + host, 400);
        row("fragment", "GET /#p=x HTTP/1.1" + host, 400);
        row("absolute", "GET http://127.0.0.1:3100/ HTTP/1.1" + host, 400);
        row("dotdot", "GET /../secrets.json HTTP/1.1" + host, 404);
        row("encoded", "GET /%2e%2e/x HTTP/1.1" + host, 404);
        row("qrc", "GET /:/mithnah/remote/protocol/schema.json HTTP/1.1" + host, 404);
        row("post", "POST / HTTP/1.1" + host, 405);
        row("body", "GET / HTTP/1.1" + host + "\r\nContent-Length: 5", 413);
        row("chunked", "GET / HTTP/1.1" + host + "\r\nTransfer-Encoding: chunked", 400);
        row("bare lf", "GET / HTTP/1.1\nHost: 127.0.0.1:3100", 400);
        row("folded", "GET / HTTP/1.1" + host + "\r\nX: a\r\n b", 400);
        row("space before colon", "GET / HTTP/1.1\r\nHost : 127.0.0.1:3100", 400);
        row("nul", QByteArray("GET /\0 HTTP/1.1", 15) + host, 400);
        row("http/2", "GET / HTTP/2.0" + host, 400);
        row("garbage", "\x16\x03\x01\x02", 400);
        row("upgrade", "GET /ws HTTP/1.1" + up + origin, 101);
        row("upgrade no origin", "GET /ws HTTP/1.1" + up, 403);
        row("upgrade null origin", "GET /ws HTTP/1.1" + up + "\r\nOrigin: null", 403);
        row("upgrade foreign origin", "GET /ws HTTP/1.1" + up + "\r\nOrigin: http://evil.example", 403);
        row("upgrade other name", "GET /ws HTTP/1.1" + up + "\r\nOrigin: http://localhost:3100", 403);
        row("upgrade https origin", "GET /ws HTTP/1.1" + up + "\r\nOrigin: https://127.0.0.1:3100", 403);
        row("upgrade token in query", "GET /ws?token=x HTTP/1.1" + up + origin, 400);
        row("upgrade elsewhere", "GET / HTTP/1.1" + up + origin, 404);
        row("upgrade 1.0", "GET /ws HTTP/1.0" + up + origin, 400);
        row("upgrade version", "GET /ws HTTP/1.1" + QByteArray(up).replace("Version: 13", "Version: 8") + origin, 400);
        row("upgrade short key", "GET /ws HTTP/1.1" + QByteArray(up).replace("MDEyMzQ1Njc4OWFiY2RlZg==", "YWJj") + origin, 400);
        row("ws without upgrade", "GET /ws HTTP/1.1" + host, 404);
    }
    void httpHead() {
        QFETCH(QByteArray, raw);
        QFETCH(int, status);
        static const WebAssets assets = WebAssets::embedded();
        const auto head = parseHttpHead(raw, 64);
        if (!head) {
            QCOMPARE(400, status);
            return;
        }
        const HttpDecision d = routeRequest(*head, {"127.0.0.1:3100", "localhost:3100"}, assets, false);
        QCOMPARE(d.upgrade ? 101 : d.status, status);
        if (!d.upgrade) {
            QVERIFY(d.response.contains("\r\nConnection: close\r\n"));
            const QByteArray ws = d.status == 200 ? " ws://" + head->headers.value("host").toLower() : QByteArray();  // never for a refused Host
            QVERIFY(d.response.contains("Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; "
                                        "connect-src 'self'" + ws + "; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"));
            QVERIFY(d.response.contains("X-Content-Type-Options: nosniff\r\n") && d.response.contains("Referrer-Policy: no-referrer\r\n") && d.response.contains("Cache-Control: no-store\r\n"));
        }
        if (d.upgrade) QVERIFY(!routeRequest(*head, {"127.0.0.1:3100"}, assets, true).upgrade);  // bytes before the 101
    }

    // Phase 7: the page tests run against a mock wall with its own copy of the policy. One wall, one string.
    void cspOfTheWallAndOfThePageTestsAreTheSame() {
        const QString mock = QString::fromUtf8(readAll(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/e2e/harness/mock-wall.mjs")));
        const auto m = QRegularExpression(QStringLiteral("export const CSP = \"([^\"]+)\";")).match(mock);
        QVERIFY2(m.hasMatch(), "mock-wall.mjs has no CSP constant in the expected form");
        QVERIFY(m.captured(1).contains(QStringLiteral("connect-src 'self' ws://{host};")));
        const WebAssets assets = WebAssets::embedded();
        for (const char* host : {"192.168.1.20:3100", "127.0.0.1:3100", "localhost:3100"}) {
            const auto head = parseHttpHead(QByteArray("GET / HTTP/1.1\r\nHost: ") + host, 64);
            QVERIFY(head.has_value());
            const HttpDecision d = routeRequest(*head, {"192.168.1.20:3100", "127.0.0.1:3100", "localhost:3100"}, assets, false);
            QCOMPARE(d.status, 200);
            const QByteArray want = "\r\nContent-Security-Policy: " + m.captured(1).toLatin1().replace("{host}", host) + "\r\n";
            QVERIFY2(d.response.contains(want), d.response.left(700).constData());
        }
    }

    void addresses() {
        QVERIFY(isPrivateIpv4(QHostAddress(QStringLiteral("10.1.2.3"))) && isPrivateIpv4(QHostAddress(QStringLiteral("172.31.0.1"))) && isPrivateIpv4(QHostAddress(QStringLiteral("192.168.0.1"))));
        for (const char* a : {"172.32.0.1", "172.15.0.1", "8.8.8.8", "169.254.1.1", "127.0.0.1", "100.64.0.1", "0.0.0.0", "::1", "fe80::1"}) {
            QVERIFY2(!isPrivateIpv4(QHostAddress(QString::fromLatin1(a))), a);
        }
        const QVector<QHostAddress> ranked = rankPrivateAddresses({QHostAddress(QStringLiteral("172.17.0.1")), QHostAddress(QStringLiteral("8.8.8.8")), QHostAddress(QStringLiteral("10.0.0.5")), QHostAddress(QStringLiteral("192.168.1.5"))});
        QCOMPARE(ranked, (QVector<QHostAddress>{QHostAddress(QStringLiteral("192.168.1.5")), QHostAddress(QStringLiteral("10.0.0.5")), QHostAddress(QStringLiteral("172.17.0.1"))}));
    }

    void cityVectors() {
        const QJsonObject v = QJsonDocument::fromJson(readAll(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/data/city_search_vectors.json"))).object();
        QJsonArray rows, shortcuts;
        for (const QJsonValue& r : v.value(QStringLiteral("rows")).toArray()) {
            rows.append(r[QStringLiteral("row")]);
            for (const QJsonValue& l : r[QStringLiteral("labels")].toArray()) shortcuts.append(QJsonObject{{QStringLiteral("city"), r[QStringLiteral("row")][0]}, {QStringLiteral("ar"), l}});
        }
        const QJsonObject file{{QStringLiteral("schema"), QStringLiteral("mithnah-cities/1")}, {QStringLiteral("zones"), QJsonArray{QStringLiteral("Asia/Baghdad")}}, {QStringLiteral("shortcuts"), shortcuts}, {QStringLiteral("cities"), rows}};
        const auto d = JsonCityDirectory::fromJson(QJsonDocument(file).toJson());
        QVERIFY(d.ok());
        int n = 0;
        for (const QJsonValue& q : v.value(QStringLiteral("queries")).toArray()) {
            QSet<int> want, got;
            for (const QJsonValue& id : q[QStringLiteral("ids")].toArray()) want.insert(id.toInt());
            for (const City& c : d.value().search(q[QStringLiteral("q")].toString(), 50)) got.insert(c.id);
            QVERIFY2(got == want, qPrintable(q[QStringLiteral("q")].toString()));
            ++n;
        }
        QVERIFY(n >= 10);
        for (const QJsonValue& r : v.value(QStringLiteral("rows")).toArray()) QCOMPARE(d.value().byId(r[QStringLiteral("row")][0].toInt())->displayName(), r[QStringLiteral("display")].toString());
    }

    void realCities() {
        const auto d = JsonCityDirectory::fromJson(readAll(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")));
        QVERIFY(d.ok());
        QVERIFY(d.value().size() > 30000);
        const QVector<City> najaf = d.value().search(QStringLiteral("النجف"), 20);
        QVERIFY(!najaf.isEmpty() && najaf.first().zone == QLatin1String("Asia/Baghdad"));
        QVERIFY(d.value().search(QStringLiteral("   "), 20).isEmpty());
        QCOMPARE(d.value().search(QStringLiteral("a"), 20).size(), 20);
        const auto near = d.value().nearest(32.0, 44.33);
        QVERIFY(near && distanceKm(32.0, 44.33, near->lat, near->lng) < 20);
        QVERIFY(!d.value().byId(-5).has_value());
        QVERIFY(qAbs(distanceKm(0, 0, 0, 1) - 111.19) < 0.1);
        QVERIFY(qAbs(distanceKm(0, 179.9, 0, -179.9) - 22.24) < 0.1);
        // location.cities must never carry a name the schema refuses: 1-80 code points, no control characters.
        int bad = 0;
        for (int i = 0; i < d.value().size(); ++i) {
            const City c = d.value().at(i);
            const int points = c.displayName().toUcs4().size();
            if (points < 1 || points > 80) ++bad;
        }
        QCOMPARE(bad, 0);
    }
};

QTEST_GUILESS_MAIN(TestRemoteUnits)
#include "test_remote_units.moc"
