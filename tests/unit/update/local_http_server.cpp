#include "local_http_server.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QMutexLocker>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include "update/update_errors.h"

namespace mithnah::update::test {

LocalHttpServer::LocalHttpServer(QByteArray body) : body_(std::move(body)) {
    thread_.reset(QThread::create([this] { serve(); }));
    thread_->start();
    QElapsedTimer t;
    t.start();
    while (portReady_.load() == 0 && t.elapsed() < 10000) QThread::msleep(5);
    port_ = portReady_.load();
}

LocalHttpServer::~LocalHttpServer() {
    stop_ = true;
    thread_->wait();
}

QString LocalHttpServer::url(const QString& path) const { return QStringLiteral("http://127.0.0.1:%1%2").arg(port_).arg(path); }

void LocalHttpServer::cutNext(int requests, qint64 bytes) {
    QMutexLocker l(&mutex_);
    cutRequests_ = requests;
    cutBytes_ = bytes;
}
void LocalHttpServer::setIgnoreRange(bool on) {
    QMutexLocker l(&mutex_);
    ignoreRange_ = on;
}
void LocalHttpServer::setBadContentRange(bool on) {
    QMutexLocker l(&mutex_);
    badContentRange_ = on;
}
void LocalHttpServer::setStatus(int status) {
    QMutexLocker l(&mutex_);
    status_ = status;
}
void LocalHttpServer::setBody(QByteArray body) {
    QMutexLocker l(&mutex_);
    body_ = std::move(body);
}
QStringList LocalHttpServer::rangesSeen() const {
    QMutexLocker l(&mutex_);
    return ranges_;
}
int LocalHttpServer::requestCount() const {
    QMutexLocker l(&mutex_);
    return ranges_.size();
}

void LocalHttpServer::serve() {
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) return;
    portReady_ = server.serverPort();
    while (!stop_) {
        if (!server.waitForNewConnection(50)) continue;
        std::unique_ptr<QTcpSocket> sock(server.nextPendingConnection());
        if (sock) handle(*sock);
    }
}

void LocalHttpServer::handle(QTcpSocket& sock) {
    QByteArray req;
    QElapsedTimer t;
    t.start();
    while (!req.contains("\r\n\r\n") && t.elapsed() < 5000) {
        if (!sock.waitForReadyRead(100)) continue;
        req += sock.readAll();
    }
    QByteArray range;
    for (const QByteArray& line : req.split('\n')) {
        if (line.toLower().startsWith("range:")) range = line.mid(6).trimmed();
    }
    QByteArray body;
    int cut = -1;
    bool ignore = false, lie = false;
    int status = 0;
    {
        QMutexLocker l(&mutex_);
        ranges_ << QString::fromLatin1(range);
        body = body_;
        if (cutRequests_ > 0) {
            --cutRequests_;
            cut = static_cast<int>(cutBytes_);
        }
        ignore = ignoreRange_;
        lie = badContentRange_;
        status = status_;
    }
    QByteArray head;
    QByteArray payload;
    if (status != 0) {
        head = "HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    } else {
        qint64 start = 0;
        if (!ignore && range.startsWith("bytes=") && range.endsWith("-")) start = range.mid(6, range.size() - 7).toLongLong();
        if (start >= body.size() && start > 0) {
            head = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + QByteArray::number(body.size()) +
                   "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        } else if (start > 0) {
            payload = body.mid(static_cast<int>(start));
            const qint64 claimed = lie ? start + 1 : start;
            head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(claimed) + "-" +
                   QByteArray::number(body.size() - 1) + "/" + QByteArray::number(body.size()) +
                   "\r\nContent-Length: " + QByteArray::number(payload.size()) + "\r\nConnection: close\r\n\r\n";
        } else {
            payload = body;
            head = "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(payload.size()) + "\r\nConnection: close\r\n\r\n";
        }
    }
    sock.write(head);
    if (cut >= 0 && cut < payload.size()) {
        sock.write(payload.left(cut));
        while (sock.bytesToWrite() > 0 && sock.waitForBytesWritten(2000)) {
        }
        // Cut mid-body: an orderly close (FIN) short of Content-Length. Not abort(): its RST lets the receiver's stack drop bytes it
        // has not read yet, so the exact offsets the tests check would depend on timing.
        sock.disconnectFromHost();
        if (sock.state() != QAbstractSocket::UnconnectedState) sock.waitForDisconnected(2000);
        return;
    }
    sock.write(payload);
    while (sock.bytesToWrite() > 0 && sock.waitForBytesWritten(2000)) {
    }
    sock.disconnectFromHost();
    if (sock.state() != QAbstractSocket::UnconnectedState) sock.waitForDisconnected(2000);
}

common::Result<void> SocketHttpClient::get(const HttpGet& request, HttpSink& sink) {
    const QUrl url(request.url);
    QTcpSocket sock;
    sock.connectToHost(url.host(), static_cast<quint16>(url.port(80)));
    if (!sock.waitForConnected(5000)) return common::Error{errors::kTransport, "connect failed"};
    QByteArray req = "GET " + url.path(QUrl::FullyEncoded).toLatin1() + " HTTP/1.1\r\nHost: " + url.host().toLatin1() +
                     "\r\nConnection: close\r\n";
    if (request.rangeStart) req += "Range: bytes=" + QByteArray::number(*request.rangeStart) + "-\r\n";
    req += "\r\n";
    sock.write(req);
    sock.waitForBytesWritten(5000);
    QByteArray buf;
    int headerEnd = -1;
    while ((headerEnd = buf.indexOf("\r\n\r\n")) < 0) {
        if (!sock.waitForReadyRead(5000)) return common::Error{errors::kTransport, "no response head"};
        buf += sock.readAll();
    }
    HttpResponseHead head;
    const QList<QByteArray> lines = buf.left(headerEnd).split('\n');
    const QList<QByteArray> statusLine = lines.value(0).trimmed().split(' ');
    head.status = statusLine.value(1).toInt();
    for (const QByteArray& raw : lines.mid(1)) {
        const QByteArray line = raw.trimmed();
        const int colon = line.indexOf(':');
        if (colon < 0) continue;
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "content-length") head.contentLength = value.toLongLong();
        if (name == "content-range") head.contentRange = value;
    }
    if (!sink.onHead(head)) return common::Error{errors::kCancelled, "sink stopped after head"};
    QByteArray rest = buf.mid(headerEnd + 4);
    qint64 received = 0;
    auto deliver = [&](const QByteArray& chunk) {
        if (chunk.isEmpty()) return true;
        received += chunk.size();
        return sink.onData(chunk.constData(), static_cast<size_t>(chunk.size()));
    };
    if (!deliver(rest)) return common::Error{errors::kCancelled, "sink stopped"};
    while (!head.contentLength || received < *head.contentLength) {
        if (sock.bytesAvailable() == 0 && !sock.waitForReadyRead(3000)) break;
        if (!deliver(sock.readAll())) return common::Error{errors::kCancelled, "sink stopped"};
    }
    if (head.contentLength && received < *head.contentLength) return common::Error{errors::kTransport, "connection cut"};
    return {};
}

}  // namespace mithnah::update::test
