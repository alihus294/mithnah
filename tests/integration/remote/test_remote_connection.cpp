// One Connection on a real socket, with the order of its first events forced: what arrives before the event loop's first turn. The whole
// server is tested in test_remote_server.cpp and, over raw sockets, in raw_suite.py.
#include <QtTest>

#include <QElapsedTimer>
#include <QTimer>
#include <QWebSocket>

#include <algorithm>
#include <QTcpServer>
#include <QTcpSocket>

#include "remote/server/connection.h"

using namespace mithnah::remote;

namespace {

/// A client frame (masked, as a browser sends it). `length` lets a test send only the start of a frame.
QByteArray clientFrame(int opcode, const QByteArray& payload) {
    QByteArray f;
    f.append(static_cast<char>(0x80 | opcode));
    f.append(static_cast<char>(0x80 | payload.size()));  // payloads below 126 bytes only
    const char mask[4] = {0x11, 0x22, 0x33, 0x44};
    f.append(mask, 4);
    for (int i = 0; i < payload.size(); ++i) f.append(static_cast<char>(payload.at(i) ^ mask[i % 4]));
    return f;
}

QByteArray closePayload(int code) { return QByteArray(1, static_cast<char>(code >> 8)) + QByteArray(1, static_cast<char>(code & 0xFF)); }

/// The server's close frame for `code`: unmasked, nothing else.
QByteArray serverClose(int code) { return QByteArray(1, static_cast<char>(0x88)) + QByteArray(1, 2) + closePayload(code); }

/// A Connection on a real socket, upgraded; the host closes it with 4403 on its first text message, or when the test says.
struct WsPair {
    struct Host final : ConnectionHost {
        HttpDecision connectionHead(ConnectionId, const std::optional<HttpHead>&, bool) override {
            HttpDecision d;
            d.upgrade = true;
            return d;
        }
        void connectionText(ConnectionId, const QString&) override {
            ++texts;
            if (closeOnText) connection->closeWith(4403);
        }
        void connectionAuthTimeout(ConnectionId) override {}
        void connectionViolation(ConnectionId) override {}
        void connectionWritable(ConnectionId) override {}
        void connectionClosing(ConnectionId) override { ++closing; }
        void connectionGone(ConnectionId) override {
            ++gone;
            connection->deleteLater();
        }
        Connection* connection = nullptr;
        bool closeOnText = true;
        int texts = 0, closing = 0, gone = 0;
    } host;
    QTcpServer listener;
    QTcpSocket client;
    QByteArray got;  ///< everything the client received after the 101

    bool open(const RemoteLimits& limits) {
        if (!listener.listen(QHostAddress::LocalHost)) return false;
        client.connectToHost(QHostAddress::LocalHost, listener.serverPort());
        if (!client.waitForConnected(5000) || !listener.waitForNewConnection(5000)) return false;
        host.connection = new Connection(1, listener.nextPendingConnection(), host, limits, nullptr);
        client.write("GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
        QByteArray head;
        QElapsedTimer t;
        t.start();
        while (!head.contains("\r\n\r\n") && t.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            head += client.readAll();
        }
        if (!head.startsWith("HTTP/1.1 101")) return false;
        got = head.mid(head.indexOf("\r\n\r\n") + 4);
        QObject::connect(&client, &QTcpSocket::readyRead, &client, [this] { got += client.readAll(); });
        return true;
    }
    void spin(int ms) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
};

}  // namespace

class TestRemoteConnection : public QObject {
    Q_OBJECT
private slots:
    /// Windows may deliver the request before the first turn of the event loop, where the new connection looks once whether data or a
    /// disconnect came before it was connected. The page is then written and the socket closing, not gone: it must still go out whole
    /// (CI 49048328870: pages of 0 bytes).
    void aPageAnsweredBeforeTheFirstLookArrivesWhole() {
        struct Host final : ConnectionHost {
            HttpDecision connectionHead(ConnectionId, const std::optional<HttpHead>&, bool) override {
                HttpDecision d;
                d.response = "HTTP/1.1 200 OK\r\n\r\n" + QByteArray(300000, 'x');
                d.status = 200;
                return d;
            }
            void connectionText(ConnectionId, const QString&) override {}
            void connectionAuthTimeout(ConnectionId) override {}
            void connectionViolation(ConnectionId) override {}
            void connectionWritable(ConnectionId) override {}
            void connectionClosing(ConnectionId) override {}
            void connectionGone(ConnectionId) override {   // as RemoteServer does it
                ++gone;
                connection->deleteLater();
            }
            Connection* connection = nullptr;
            int gone = 0;
        } host;
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost));
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, listener.serverPort());
        QVERIFY(client.waitForConnected(5000));
        QVERIFY(listener.waitForNewConnection(5000));
        QTcpSocket* socket = listener.nextPendingConnection();
        host.connection = new Connection(1, socket, host, RemoteLimits(), nullptr);
        client.write("GET / HTTP/1.1\r\nHost: x\r\n\r\n");
        QVERIFY(client.waitForBytesWritten(5000));
        QVERIFY(socket->waitForReadyRead(5000));   // delivers readyRead here, before any event of the connection
        QByteArray got;
        connect(&client, &QTcpSocket::readyRead, &client, [&] { got += client.readAll(); });
        QTRY_COMPARE(host.gone, 1);
        QTRY_COMPARE(client.state(), QAbstractSocket::UnconnectedState);
        got += client.readAll();
        QCOMPARE(got.size(), 300000 + 19);
    }
    /// What the look is for: the phone was gone before the server could listen to it.
    void aPhoneThatLeftBeforeTheFirstLookIsForgotten() {
        struct Host final : ConnectionHost {
            HttpDecision connectionHead(ConnectionId, const std::optional<HttpHead>&, bool) override { return {}; }
            void connectionText(ConnectionId, const QString&) override {}
            void connectionAuthTimeout(ConnectionId) override {}
            void connectionViolation(ConnectionId) override {}
            void connectionWritable(ConnectionId) override {}
            void connectionClosing(ConnectionId) override {}
            void connectionGone(ConnectionId) override { ++gone; }
            int gone = 0;
        } host;
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost));
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, listener.serverPort());
        QVERIFY(client.waitForConnected(5000));
        QVERIFY(listener.waitForNewConnection(5000));
        QTcpSocket* socket = listener.nextPendingConnection();
        client.abort();
        (void)socket->waitForDisconnected(5000);   // signal emitted before anyone listens
        QCOMPARE(socket->state(), QAbstractSocket::UnconnectedState);
        Connection connection(1, socket, host, RemoteLimits(), nullptr);
        QTRY_COMPARE(host.gone, 1);
    }

    /// Rulings 301, 314, 412: QWebSocket::close() closed the TCP socket at once, so a frame of the phone that came after the close frame
    /// met a closed socket, the kernel reset the connection, and the phone lost the close frame (1006). Now the server waits for the
    /// phone's close frame, reading and skipping what comes before it, and parses or answers none of it.
    void closeWaitsForThePeersCloseWithAFrameUnread() {
        WsPair p;
        RemoteLimits limits;
        limits.closeLingerMs = 5000;
        QVERIFY(p.open(limits));
        p.client.write(clientFrame(1, "hello"));
        QTRY_COMPARE(p.got, serverClose(4403));
        QCOMPARE(p.host.texts, 1);
        QCOMPARE(p.host.closing, 1);
        QCOMPARE(p.host.connection->phase(), Connection::Phase::Closing);
        // The phone has not read the close frame yet and sends on: a ping, a text, a ping split across two writes.
        p.client.write(clientFrame(9, "ping") + clientFrame(1, "after the close") + clientFrame(9, "two").left(3));
        p.spin(150);
        p.client.write(clientFrame(9, "two").mid(3));
        p.spin(300);
        QCOMPARE(p.client.state(), QAbstractSocket::ConnectedState);  // the server waits for the phone's close
        QCOMPARE(p.host.texts, 1);                                    // nothing after the close frame reaches the host
        QCOMPARE(p.got, serverClose(4403));                           // no pong, no second close frame
        QCOMPARE(p.host.gone, 0);
        // The phone answers the close: the server closes the TCP connection at once, not after the linger.
        QElapsedTimer t;
        t.start();
        p.client.write(clientFrame(8, closePayload(4403)));
        QTRY_COMPARE_WITH_TIMEOUT(p.client.state(), QAbstractSocket::UnconnectedState, 2000);
        QVERIFY2(t.elapsed() < 2000, qPrintable(QString::number(t.elapsed())));
        QTRY_COMPARE(p.host.gone, 1);
        QCOMPARE(p.got, serverClose(4403));
    }

    /// Closed while QWebSocket holds half a frame (header read, payload not): its 5 s wait timer must not later close the socket with a
    /// second close frame (1001), and with the frame boundaries unknown the server waits for EOF (or the linger), never guessing a close.
    void aHalfFrameInsideQWebSocketDoesNotCloseTheSocketLater() {
        WsPair p;
        p.host.closeOnText = false;
        RemoteLimits limits;
        limits.closeLingerMs = 8000;
        QVERIFY(p.open(limits));
        const QByteArray text = clientFrame(1, "0123456789");
        p.client.write(text.left(9));  // header, mask and 3 of 10 payload bytes
        // QWebSocket has read the header and waits for the rest: its frame parser's wait timer runs (not left to timing).
        const auto qtWaits = [&p] {
            const QWebSocket* ws = p.host.connection->findChild<QWebSocket*>();
            if (ws == nullptr) return false;
            const QList<QTimer*> timers = ws->findChildren<QTimer*>();
            return std::any_of(timers.begin(), timers.end(), [](const QTimer* t) { return t->isActive(); });
        };
        QTRY_VERIFY(qtWaits());
        p.host.connection->closeWith(4403);
        QTRY_COMPARE(p.got, serverClose(4403));
        // The rest of the frame, then a real close frame: the server does not know where the frames begin, so it must not take this
        // (or anything that looks like one) for the phone's close; it waits for EOF or the linger.
        p.client.write(text.mid(9) + clientFrame(8, closePayload(1000)));
        p.spin(5600);  // past QWebSocket's 5 s wait
        QCOMPARE(p.got, serverClose(4403));
        QCOMPARE(p.client.state(), QAbstractSocket::ConnectedState);
        QCOMPARE(p.host.texts, 0);
        QCOMPARE(p.host.gone, 0);
        QElapsedTimer t;
        t.start();
        p.client.disconnectFromHost();  // EOF ends the wait
        QTRY_COMPARE_WITH_TIMEOUT(p.host.gone, 1, 2000);
        QVERIFY2(t.elapsed() < 2000, qPrintable(QString::number(t.elapsed())));
    }

    /// The server goes away (app exit) while a connection is in its close handshake, socket still open: no second close frame (1001 from
    /// ~QWebSocket), no crash (the sanitizer build runs this too).
    void destroyedWhileClosingWritesNoSecondCloseFrame() {
        WsPair p;
        RemoteLimits limits;
        limits.closeLingerMs = 5000;
        QVERIFY(p.open(limits));
        p.client.write(clientFrame(1, "hello"));
        QTRY_COMPARE(p.got, serverClose(4403));
        QCOMPARE(p.host.connection->phase(), Connection::Phase::Closing);
        delete p.host.connection;  // as ~RemoteServer does with the connections left
        p.host.connection = nullptr;
        QTRY_COMPARE(p.client.state(), QAbstractSocket::UnconnectedState);
        p.got += p.client.readAll();
        QCOMPARE(p.got, serverClose(4403));
        QCOMPARE(p.host.gone, 0);  // destruction is not a goodbye: the host is not called back from the destructor
    }

    /// A read full of tiny frames is skipped in time proportional to its size (the first version copied the rest of the read for every
    /// frame: about 350 MB of copying per 64 KiB read of 6-byte frames, on the GUI thread).
    void skippingTinyFramesIsLinear() {
        WsPair p;
        RemoteLimits limits;
        limits.closeLingerMs = 60000;
        QVERIFY(p.open(limits));
        p.client.write(clientFrame(1, "hello"));
        QTRY_COMPARE(p.got, serverClose(4403));
        QByteArray tiny;
        const QByteArray pong = clientFrame(10, QByteArray());  // 6 bytes
        while (tiny.size() < 16 * 1024 * 1024) tiny += pong;
        QElapsedTimer t;
        t.start();
        p.client.write(tiny + clientFrame(8, closePayload(1000)));
        QTRY_COMPARE_WITH_TIMEOUT(p.host.gone, 1, 20000);
        // Linear: well under a second here even in a debug build; the copying version took tens of seconds for these 16 MiB.
        QVERIFY2(t.elapsed() < 8000, qPrintable(QString::number(t.elapsed())));
    }

    /// The scan of one client frame (RFC 6455 5.2), as used while closing.
    void scanClientFrameReadsHeadersStrictly() {
        const auto scan = [](const QByteArray& b, int* headOut = nullptr, quint64* lengthOut = nullptr) {
            int head = 0;
            quint64 length = 0;
            const ClientScan r = scanClientFrame(reinterpret_cast<const quint8*>(b.constData()), b.size(), 8192, head, length);
            if (headOut) *headOut = head;
            if (lengthOut) *lengthOut = length;
            return r;
        };
        int head = 0;
        quint64 length = 0;
        QVERIFY(scan(clientFrame(1, "abc"), &head, &length) == ClientScan::Frame);
        QCOMPARE(head, 6);
        QCOMPARE(length, quint64(3));
        QVERIFY(scan(clientFrame(1, "abc").left(5)) == ClientScan::NeedMore);
        QVERIFY(scan(QByteArray(1, static_cast<char>(0x81))) == ClientScan::NeedMore);
        QVERIFY(scan(clientFrame(8, closePayload(1000))) == ClientScan::Close);
        QVERIFY(scan(clientFrame(8, QByteArray())) == ClientScan::Close);
        QVERIFY(scan(clientFrame(8, closePayload(1000)).left(7)) == ClientScan::NeedMore);   // its payload is still coming
        QVERIFY(scan(clientFrame(8, closePayload(768))) == ClientScan::Lost);                 // not a close code
        QVERIFY(scan(clientFrame(8, "x")) == ClientScan::Lost);                               // one byte of payload
        QVERIFY(scan(clientFrame(3, "x")) == ClientScan::Lost);                               // reserved opcode
        QByteArray unmasked = clientFrame(1, "x");
        unmasked[1] = 1;
        QVERIFY(scan(unmasked) == ClientScan::Lost);
        QByteArray rsv = clientFrame(1, "x");
        rsv[0] = static_cast<char>(0xC1);
        QVERIFY(scan(rsv) == ClientScan::Lost);
        QByteArray fragmentedPing = clientFrame(9, "x");
        fragmentedPing[0] = 0x09;
        QVERIFY(scan(fragmentedPing) == ClientScan::Lost);
        QByteArray big;  // 16-bit length 9000: over the frame limit
        big.append(static_cast<char>(0x81)).append(static_cast<char>(0x80 | 126)).append(static_cast<char>(9000 >> 8)).append(static_cast<char>(9000 & 0xFF)).append("abcd");
        QVERIFY(scan(big) == ClientScan::Lost);
        QByteArray mid;  // 16-bit length 200: a frame
        mid.append(static_cast<char>(0x81)).append(static_cast<char>(0x80 | 126)).append(static_cast<char>(0)).append(static_cast<char>(200)).append("abcd");
        QVERIFY(scan(mid, &head, &length) == ClientScan::Frame);
        QCOMPARE(head, 8);
        QCOMPARE(length, quint64(200));
    }

    /// A phone that never answers: the linger ends it, by itself, with nothing left unread.
    void aSilentPeerIsReleasedAfterTheLinger() {
        WsPair p;
        RemoteLimits limits;
        limits.closeLingerMs = 600;
        QVERIFY(p.open(limits));
        QElapsedTimer t;
        t.start();
        p.client.write(clientFrame(1, "hello"));
        QTRY_COMPARE(p.got, serverClose(4403));
        QTRY_COMPARE_WITH_TIMEOUT(p.host.gone, 1, 3000);
        QVERIFY2(t.elapsed() >= 500, qPrintable(QString::number(t.elapsed())));
        QTRY_COMPARE(p.client.state(), QAbstractSocket::UnconnectedState);
    }
};

QTEST_GUILESS_MAIN(TestRemoteConnection)
#include "test_remote_connection.moc"
