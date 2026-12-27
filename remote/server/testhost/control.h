// The testhost's control port: how a test plays the person at the wall. HTTP on 127.0.0.1 only, one JSON command per request:
//   curl -s http://127.0.0.1:<control>/ -d '{"cmd":"pairing.open"}'
// This exists only in the testhost executable; the server library has no such door. Every answer is {"ok":bool, ...} and carries the
// full status (see status()), so a test needs no second request.
//
//   status
//   pairing.open | pairing.close
//   time.confirm | time.decline                    the pending time.sync proposal (apply / decline)
//   wall {do: locationDecide, outcome: confirmed|declined|expired|failed}
//                                                  the person at the wall answers the pending location.setCoords (README 4.4): «نعم»,
//                                                  «لا», no answer for 60 s, or «نعم» while the settings file is locked (busy)
//   device.revoke {id} | device.revokeAll
//   wall {do: next|prev|first|last|goto|blank|close|open|tracker.open|tracker.next|tracker.prev|tracker.reset|tracker.close, page?, kind?, id?}
//   busy {on}                                      the wall refuses remote changes (onboarding, update)
//   imams {list: ["..."]}                         the wall's list of imams, as the settings would store it
//   clockWarning {value: none|tz_mismatch|clock_behind}
//   clock.advance {ms}                             moves the wall clock and every limiter/expiry clock; socket timers stay real
//   addresses {list: ["192.168.1.5"]}              what the next address poll sees; applied at once
//   gauges.reset                                   longestStallMs and peakObjects start again from zero
//   quit
#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QTcpServer>
#include <QTimer>
#include <QVector>

#include "fake_wall.h"
#include "storage/file_ops.h"

namespace mithnah::testhost {

/// The real disk, except that while `locked` every rename onto config.json fails as a file held by another program would (storage.transient).
class LockableFileOps final : public storage::FileOps {
public:
    common::Result<QByteArray> readAll(const QString& p) override { return real_.readAll(p); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override { return real_.createTruncate(p); }
    common::Status replace(const QString& a, const QString& b) override {
        if (locked && b.endsWith(QLatin1String("/config.json"))) return common::Status::failure(storage::kErrTransient, "testhost lock");
        return real_.replace(a, b);
    }
    common::Status syncDir(const QString& d) override { return real_.syncDir(d); }
    common::Status remove(const QString& p) override { return real_.remove(p); }
    bool exists(const QString& p) override { return real_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return real_.listFiles(d); }
    void pause(int ms) override { real_.pause(ms); }
    bool locked = false;

private:
    storage::FileOps& real_ = storage::platformFileOps();
};

class Control final : public QObject {
    Q_OBJECT
public:
    Control(FakeWall& wall, QVector<QHostAddress>& addresses, LockableFileOps* disk = nullptr, QObject* parent = nullptr);
    bool listen(quint16 port) { return server_.listen(QHostAddress(QHostAddress::LocalHost), port); }
    quint16 port() const { return server_.serverPort(); }
    /// Watches the remote server's listening sockets from inside Qt's accept loop: every accepted connection costs `slowUs` more (busy,
    /// like the slow accept of a Windows PC; 0: nothing), and the most socket and connection objects alive at once are counted.
    void watchAccepts(int slowUs);

signals:
    void quitRequested();

private:
    void serve(QTcpSocket* socket);
    QJsonObject run(const QJsonObject& request);
    QJsonObject status() const;

    FakeWall& wall_;
    QVector<QHostAddress>& addresses_;
    LockableFileOps* disk_;
    QTcpServer server_;
    QTimer beat_;
    QElapsedTimer sinceBeat_;
    qint64 longestStallMs_ = 0;
    int peakObjects_ = 0;
};

}  // namespace mithnah::testhost
