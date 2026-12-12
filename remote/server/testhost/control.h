// The testhost's control port: how a test plays the person at the wall. HTTP on 127.0.0.1 only, one JSON command per request:
//   curl -s http://127.0.0.1:<control>/ -d '{"cmd":"pairing.open"}'
// This exists only in the testhost executable; the server library has no such door. Every answer is {"ok":bool, ...} and carries the
// full status (see status()), so a test needs no second request.
//
//   status
//   pairing.open | pairing.close
//   time.confirm | time.decline                    the pending time.sync proposal ("اعتماد" / "إلغاء")
//   device.revoke {id} | device.revokeAll
//   wall {do: next|prev|first|last|goto|blank|close|open|tracker.open|tracker.next|tracker.prev|tracker.reset|tracker.close, page?, kind?, id?}
//   busy {on}                                      the wall refuses remote changes (onboarding, update)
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

namespace mithnah::testhost {

class Control final : public QObject {
    Q_OBJECT
public:
    Control(FakeWall& wall, QVector<QHostAddress>& addresses, QObject* parent = nullptr);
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
    QTcpServer server_;
    QTimer beat_;
    QElapsedTimer sinceBeat_;
    qint64 longestStallMs_ = 0;
    int peakObjects_ = 0;
};

}  // namespace mithnah::testhost
