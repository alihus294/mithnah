// One Connection on a real socket, with the order of its first events forced: what arrives before the event loop's first turn. The whole
// server is tested in test_remote_server.cpp and, over raw sockets, in raw_suite.py.
#include <QtTest>

#include <QTcpServer>
#include <QTcpSocket>

#include "remote/server/connection.h"

using namespace mithnah::remote;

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
};

QTEST_GUILESS_MAIN(TestRemoteConnection)
#include "test_remote_connection.moc"
