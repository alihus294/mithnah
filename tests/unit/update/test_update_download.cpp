// Resumable download against a local HTTP server (work order 6B: "resume test against local server"). Every case runs with the
// portable SocketHttpClient test double; on Windows the core cases run again with the real WinInetHttpClient (unverified until CI).
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#include "local_http_server.h"
#include "update/feed.h"
#include "update/resumable_download.h"
#include "update/update_errors.h"
#ifdef _WIN32
#include "update/wininet_http_client.h"
#endif

using namespace mithnah;
using namespace mithnah::update;
using namespace mithnah::update::test;

namespace {

QByteArray makeBody(int size) {
    QByteArray b(size, '\0');
    quint32 x = 2463534242u;
    for (int i = 0; i < size; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        b[i] = static_cast<char>(x & 0xff);
    }
    return b;
}

QByteArray fileBytes(const QString& p) {
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void writeBytes(const QString& p, const QByteArray& b) {
    QFile f(p);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(b);
}

}  // namespace

class TestUpdateDownload : public QObject {
    Q_OBJECT

private:
    const QByteArray body_ = makeBody(200 * 1024 + 17);
    std::unique_ptr<LocalHttpServer> server_;
    QTemporaryDir tmp_;

    std::unique_ptr<HttpClient> client() {
        QFETCH_GLOBAL(QString, transport);
#ifdef _WIN32
        if (transport == QLatin1String("wininet")) return std::unique_ptr<HttpClient>(new WinInetHttpClient(true, 10000));
#endif
        return std::unique_ptr<HttpClient>(new SocketHttpClient);
    }
    /// The socket double delivers every byte sent before a cut, so offsets are exact. WinINet may drop the tail it had buffered, so there
    /// a resume offset only has to be plausible: something was kept, never more than was sent.
    bool offsetOk(qint64 actual, qint64 sent) {
        QFETCH_GLOBAL(QString, transport);
        return transport == QLatin1String("socket") ? actual == sent : (actual > 0 && actual <= sent);
    }
    static qint64 rangeOffset(const QString& header) {
        bool ok = false;
        const qint64 n = header.mid(6, header.size() - 7).toLongLong(&ok);
        return header.startsWith(QLatin1String("bytes=")) && header.endsWith(QLatin1Char('-')) && ok ? n : -1;
    }
    /// Files are per transport: the same test function runs once per transport in one folder, and a part or final file left by the first run
    /// would be picked up by the second.
    DownloadTarget target(const QString& baseName, QByteArray sha = QByteArray()) {
        QFETCH_GLOBAL(QString, transport);
        const QString name = transport + QLatin1Char('-') + baseName;
        DownloadTarget t;
        t.url = server_->url();
        t.size = body_.size();
        t.sha512 = sha.isEmpty() ? QCryptographicHash::hash(body_, QCryptographicHash::Sha512) : sha;
        t.partPath = tmp_.filePath(name + ".part");
        t.finalPath = tmp_.filePath(name);
        return t;
    }
    DownloadOptions opts(int attempts = 4) {
        DownloadOptions o;
        o.maxAttempts = attempts;
        o.allowLoopbackHttp = true;
        return o;
    }

private slots:
    void initTestCase_data() {
        QTest::addColumn<QString>("transport");
        QTest::newRow("socket-double") << QStringLiteral("socket");
#ifdef _WIN32
        QTest::newRow("wininet") << QStringLiteral("wininet");
#endif
    }
    void initTestCase() { QVERIFY(tmp_.isValid()); }
    void init() {
        server_.reset(new LocalHttpServer(body_));
        QVERIFY(server_->port() != 0);
    }
    void cleanup() { server_.reset(); }

    void plainDownload() {
        const DownloadTarget t = target("plain.mup");
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().requests, 1);
        QCOMPARE(fileBytes(t.finalPath), body_);
        QVERIFY(!QFile::exists(t.partPath));
        QCOMPARE(server_->rangesSeen(), QStringList{QString()});
    }

    /// Ruling 669: the finished file of an earlier call is the download when its size and hash are the feed's; anything else there is replaced.
    /// On c9e4346 the first row makes a request; the others are guards.
    void aFinishedFileIsNotFetchedAgain_data() {
        QTest::addColumn<QByteArray>("there");
        QTest::addColumn<int>("requests");
        QByteArray changed = body_;
        changed[1000] = static_cast<char>(changed[1000] ^ 1);
        QTest::newRow("the same file") << body_ << 0;
        QTest::newRow("one byte changed") << changed << 1;
        QTest::newRow("one byte short") << body_.left(body_.size() - 1) << 1;
    }
    void aFinishedFileIsNotFetchedAgain() {
        QFETCH(QByteArray, there);
        QFETCH(int, requests);
        const DownloadTarget t = target(QStringLiteral("finished-%1.mup").arg(QLatin1String(QTest::currentDataTag())).replace(QLatin1Char(' '), QLatin1Char('-')));
        writeBytes(t.finalPath, there);
        if (requests == 0) writeBytes(t.partPath, body_.left(5000));   // left from before the file was finished
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().requests, requests);
        QCOMPARE(server_->rangesSeen().size(), requests);
        QCOMPARE(fileBytes(t.finalPath), body_);
        QVERIFY(!QFile::exists(t.partPath));
    }

    void resumesAfterCutConnections() {
        server_->cutNext(2, 70000);
        const DownloadTarget t = target("cut.mup");
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().requests, 3);
        QCOMPARE(r.value().resumedRequests, 2);
        QCOMPARE(r.value().restartsFromZero, 0);
        const QStringList ranges = server_->rangesSeen();
        QCOMPARE(ranges.size(), 3);
        QCOMPARE(ranges.at(0), QString());
        QVERIFY2(offsetOk(rangeOffset(ranges.at(1)), 70000), qPrintable(ranges.at(1)));
        QVERIFY2(offsetOk(rangeOffset(ranges.at(2)), 140000), qPrintable(ranges.at(2)));
        QVERIFY(rangeOffset(ranges.at(2)) > rangeOffset(ranges.at(1)));
        QCOMPARE(fileBytes(t.finalPath), body_);
    }

    void resumesAcrossCallsFromExistingPart() {
        // A previous run (e.g. before a power cut) left 5000 good bytes.
        const DownloadTarget t = target("existing.mup");
        writeBytes(t.partPath, body_.left(5000));
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY(r.ok());
        QCOMPARE(server_->rangesSeen(), QStringList{QStringLiteral("bytes=5000-")});
        QCOMPARE(fileBytes(t.finalPath), body_);
    }

    void giveUpKeepsPartThenResumes() {
        server_->cutNext(10, 30000);
        const DownloadTarget t = target("giveup.mup");
        auto c = client();
        auto r = downloadResumable(*c, t, opts(2));
        QCOMPARE(r.error().code, std::string(errors::kTransport));
        const qint64 kept = QFileInfo(t.partPath).size();
        QVERIFY2(offsetOk(kept, 60000), qPrintable(QString::number(kept)));  // two cut requests of 30000 bytes each, kept
        QVERIFY(!QFile::exists(t.finalPath));
        server_->cutNext(0, 0);
        auto r2 = downloadResumable(*c, t, opts());
        QVERIFY(r2.ok());
        QCOMPARE(rangeOffset(server_->rangesSeen().last()), kept);
        QCOMPARE(fileBytes(t.finalPath), body_);
    }

    void serverIgnoringRangeRestartsCleanly() {
        server_->setIgnoreRange(true);
        const DownloadTarget t = target("norange.mup");
        writeBytes(t.partPath, body_.left(9000));
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY(r.ok());
        QCOMPARE(r.value().requests, 1);  // the 200 body is used as it comes, not thrown away and fetched again
        QCOMPARE(r.value().restartsFromZero, 1);
        QCOMPARE(fileBytes(t.finalPath), body_);  // not 9000 bytes + the whole file
    }

    void corruptPartIsDetectedAndRedownloaded() {
        const DownloadTarget t = target("corrupt.mup");
        QByteArray bad = body_.left(50000);
        bad[100] = static_cast<char>(bad[100] ^ 0x55);
        writeBytes(t.partPath, bad);
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().restartsFromZero, 1);
        QCOMPARE(fileBytes(t.finalPath), body_);
    }

    void lyingContentRangeRestarts() {
        server_->setBadContentRange(true);
        const DownloadTarget t = target("lie.mup");
        writeBytes(t.partPath, body_.left(1000));
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QVERIFY(r.ok());  // restart from zero gets a 200 with the whole file
        QVERIFY(r.value().restartsFromZero >= 1);
        QCOMPARE(fileBytes(t.finalPath), body_);
    }

    void oversizedPartIsTruncated() {
        const DownloadTarget t = target("big.mup");
        writeBytes(t.partPath, body_ + "extra");
        auto c = client();
        QVERIFY(downloadResumable(*c, t, opts()).ok());
        QCOMPARE(fileBytes(t.finalPath), body_);
    }

    void hashMismatchNeverPublishes() {
        const DownloadTarget t = target("mismatch.mup", QCryptographicHash::hash("other", QCryptographicHash::Sha512));
        auto c = client();
        auto r = downloadResumable(*c, t, opts());
        QCOMPARE(r.error().code, std::string(errors::kDownloadMismatch));
        QVERIFY(!QFile::exists(t.finalPath));
        QVERIFY(!QFile::exists(t.partPath));
    }

    void httpErrorStatus() {
        server_->setStatus(404);
        auto c = client();
        QCOMPARE(downloadResumable(*c, target("404.mup"), opts()).error().code, std::string(errors::kHttpStatus));
        QCOMPARE(fetchSmall(*c, server_->url(), 1000, true).error().code, std::string(errors::kHttpStatus));
    }

    void fetchSmallBody() {
        server_->setBody("{\"x\":1}");
        auto c = client();
        auto r = fetchSmall(*c, server_->url(QStringLiteral("/latest.json")), 1000, true);
        QVERIFY(r.ok());
        QCOMPARE(r.value(), QByteArray("{\"x\":1}"));
        QCOMPARE(fetchSmall(*c, server_->url(), 3, true).error().code, std::string(errors::kTooLarge));
    }

    void urlPolicy() {
        QVERIFY(checkUrl(QStringLiteral("https://example.org/a.mup"), false).ok());
        QVERIFY(!checkUrl(QStringLiteral("http://example.org/a.mup"), false).ok());
        QVERIFY(!checkUrl(QStringLiteral("http://example.org/a.mup"), true).ok());   // loopback only
        QVERIFY(!checkUrl(QStringLiteral("http://127.0.0.1/a.mup"), false).ok());    // tests must opt in
        QVERIFY(checkUrl(QStringLiteral("http://127.0.0.1:8080/a.mup"), true).ok());
        QVERIFY(!checkUrl(QStringLiteral("ftp://example.org/a.mup"), true).ok());
        QVERIFY(!checkUrl(QStringLiteral("https://user:pw@example.org/a.mup"), false).ok());
        QVERIFY(!checkUrl(QStringLiteral("file:///C:/a.mup"), true).ok());
        auto c = client();
        DownloadTarget t = target("refused.mup");
        DownloadOptions o = opts();
        o.allowLoopbackHttp = false;
        QCOMPARE(downloadResumable(*c, t, o).error().code, std::string(errors::kUrlRefused));
        QCOMPARE(server_->requestCount(), 0);
    }

    void cancelKeepsPart() {
        server_->cutNext(1, 40000);
        const DownloadTarget t = target("cancel.mup");
        auto c = client();
        std::atomic<bool> cancel{false};
        DownloadOptions o = opts(1);
        o.cancel = &cancel;
        QCOMPARE(downloadResumable(*c, t, o).error().code, std::string(errors::kTransport));
        const qint64 kept = QFileInfo(t.partPath).size();
        QVERIFY2(offsetOk(kept, 40000), qPrintable(QString::number(kept)));
        cancel = true;
        QCOMPARE(downloadResumable(*c, t, o).error().code, std::string(errors::kCancelled));
        QCOMPARE(QFileInfo(t.partPath).size(), kept);
    }
};

QTEST_GUILESS_MAIN(TestUpdateDownload)
#include "test_update_download.moc"
