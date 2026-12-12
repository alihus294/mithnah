// Test-only HTTP pieces for the resumable download tests:
//   LocalHttpServer   serves one byte array on 127.0.0.1 with Range support and fault knobs (cut the connection after N body bytes,
//                     ignore Range, lie in Content-Range, fixed status). Runs its own thread with blocking sockets.
//   SocketHttpClient  the POSIX/any-platform test double of HttpClient (QTcpSocket, HTTP/1.1, Connection: close). Production on
//                     Windows uses WinInetHttpClient; the download logic above HttpClient is the same code for both.
#pragma once

#include <QByteArray>
#include <QMutex>
#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <memory>

#include "update/http_client.h"

class QTcpSocket;

namespace mithnah::update::test {

class LocalHttpServer {
public:
    explicit LocalHttpServer(QByteArray body);
    ~LocalHttpServer();

    quint16 port() const { return port_; }
    QString url(const QString& path = QStringLiteral("/pkg.mup")) const;

    /// The next `requests` responses send only `bytes` body bytes and then drop the connection.
    void cutNext(int requests, qint64 bytes);
    void setIgnoreRange(bool on);
    void setBadContentRange(bool on);
    void setStatus(int status);  ///< 0 = normal
    void setBody(QByteArray body);

    /// Range header values received, in order ("" when a request had none).
    QStringList rangesSeen() const;
    int requestCount() const;

private:
    void serve();
    void handle(QTcpSocket& sock);

    QByteArray body_;
    int cutRequests_ = 0;
    qint64 cutBytes_ = 0;
    bool ignoreRange_ = false;
    bool badContentRange_ = false;
    int status_ = 0;
    QStringList ranges_;
    mutable QMutex mutex_;
    std::atomic<bool> stop_{false};
    std::atomic<quint16> portReady_{0};
    quint16 port_ = 0;
    std::unique_ptr<QThread> thread_;
};

class SocketHttpClient final : public HttpClient {
public:
    common::Result<void> get(const HttpGet& request, HttpSink& sink) override;
};

}  // namespace mithnah::update::test
