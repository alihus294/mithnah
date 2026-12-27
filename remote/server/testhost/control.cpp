#include "control.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>

#include "remote/server/wire.h"

namespace mithnah::testhost {

Control::Control(FakeWall& wall, QVector<QHostAddress>& addresses, LockableFileOps* disk, QObject* parent)
    : QObject(parent), wall_(wall), addresses_(addresses), disk_(disk), server_(this) {
    connect(&server_, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* socket = server_.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { serve(socket); });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
    // How long the event loop was blocked at worst: a phone that gets no answer is either starved by this or not served at all.
    sinceBeat_.start();
    connect(&beat_, &QTimer::timeout, this, [this] { longestStallMs_ = qMax(longestStallMs_, sinceBeat_.restart() - beat_.interval()); });
    beat_.start(20);
}

void Control::watchAccepts(int slowUs) {
    const QObject* server = &wall_.server();
    for (QTcpServer* listener : server->findChildren<QTcpServer*>(QString(), Qt::FindDirectChildrenOnly)) {
        connect(listener, &QTcpServer::newConnection, this, [this, server, listener, slowUs] {
            peakObjects_ = qMax(peakObjects_, server->children().size() + listener->children().size());
            QElapsedTimer t;
            t.start();
            while (t.nsecsElapsed() < slowUs * qint64(1000)) {
            }
        });
    }
}

void Control::serve(QTcpSocket* socket) {
    if (socket->property("done").toBool()) return;
    const QByteArray all = socket->peek(64 * 1024);
    const int end = all.indexOf("\r\n\r\n");
    if (end < 0) return;
    int length = 0;
    for (const QByteArray& line : all.left(end).split('\n')) {
        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
    }
    if (all.size() < end + 4 + length) return;
    socket->setProperty("done", true);
    socket->readAll();
    const QJsonObject request = QJsonDocument::fromJson(all.mid(end + 4, length)).object();
    const QByteArray body = QJsonDocument(run(request)).toJson(QJsonDocument::Compact) + '\n';
    // Access-Control-Allow-Origin: a Playwright page context may call it with fetch(); it is a loopback test port.
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\nContent-Length: " +
                  QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->disconnectFromHost();
    if (request.value(QStringLiteral("cmd")) == QLatin1String("quit")) {
        connect(socket, &QTcpSocket::disconnected, this, &Control::quitRequested);
        if (socket->state() == QAbstractSocket::UnconnectedState) emit quitRequested();
    }
}

QJsonObject Control::run(const QJsonObject& q) {
    const QString cmd = q.value(QStringLiteral("cmd")).toString();
    remote::RemoteServer& server = wall_.server();
    bool ok = true;
    QString error;
    if (cmd == QLatin1String("status") || cmd == QLatin1String("quit")) {
        // status only
    } else if (cmd == QLatin1String("pairing.open")) {
        ok = server.openPairing();
    } else if (cmd == QLatin1String("pairing.close")) {
        server.closePairing();
    } else if (cmd == QLatin1String("time.confirm")) {
        const auto pending = server.timeProposal();
        const common::Status done = pending ? server.confirmTimeProposal(pending->id) : common::Status(common::Error{"time.no_pending_proposal", ""});
        ok = done.ok();
        if (!ok) error = QString::fromStdString(done.error().code);
    } else if (cmd == QLatin1String("time.decline")) {
        const auto pending = server.timeProposal();
        ok = pending.has_value();
        if (pending) server.declineTimeProposal(pending->id);
    } else if (cmd == QLatin1String("device.revoke")) {
        ok = wall_.secrets().revokeDevice(q.value(QStringLiteral("id")).toString()).ok();
    } else if (cmd == QLatin1String("device.revokeAll")) {
        for (const security::DeviceInfo& d : wall_.secrets().devices()) ok = wall_.secrets().revokeDevice(d.id).ok() && ok;
    } else if (cmd == QLatin1String("wall") && q.value(QStringLiteral("do")).toString() == QLatin1String("locationDecide")) {
        const auto pending = server.locationProposal();
        const QString outcome = q.value(QStringLiteral("outcome")).toString(QStringLiteral("confirmed"));
        ok = pending.has_value();
        if (!pending) {
            error = QStringLiteral("no pending location");
        } else if (outcome == QLatin1String("confirmed") || outcome == QLatin1String("failed")) {
            const bool lock = outcome == QLatin1String("failed");
            if (lock && disk_ == nullptr) {
                ok = false;
                error = QStringLiteral("no lockable disk");
            } else {
                if (lock) disk_->locked = true;
                const common::Result<bool> kept = server.confirmLocationProposal(pending->id);
                if (lock) disk_->locked = false;
                ok = lock ? !kept.ok() : (kept.ok() && kept.value());
            }
        } else if (outcome == QLatin1String("declined")) {
            server.declineLocationProposal(pending->id);
        } else if (outcome == QLatin1String("expired")) {
            wall_.advance(pending->expiresInMs);   // the 60 s pass without a key press (moves the wall clock like clock.advance)
            ok = !server.locationProposal().has_value();
        } else {
            ok = false;
            error = QStringLiteral("unknown outcome");
        }
    } else if (cmd == QLatin1String("wall")) {
        appstate::AppState& s = wall_.state();
        const QString what = q.value(QStringLiteral("do")).toString();
        appstate::CommandResult r;
        if (what == QLatin1String("next")) r = s.slideshowNext();
        else if (what == QLatin1String("prev")) r = s.slideshowPrev();
        else if (what == QLatin1String("first")) r = s.slideshowFirst();
        else if (what == QLatin1String("last")) r = s.slideshowLast();
        else if (what == QLatin1String("goto")) r = s.slideshowGoto(q.value(QStringLiteral("page")).toInt());
        else if (what == QLatin1String("blank")) r = s.slideshowBlank();
        else if (what == QLatin1String("close")) r = s.slideshowClose();
        else if (what == QLatin1String("tracker.open")) r = s.trackerOpen();
        else if (what == QLatin1String("tracker.next")) r = s.trackerNext();
        else if (what == QLatin1String("tracker.prev")) r = s.trackerPrev();
        else if (what == QLatin1String("tracker.reset")) r = s.trackerReset();
        else if (what == QLatin1String("tracker.close")) r = s.trackerClose();
        else if (what == QLatin1String("open")) {
            const auto kind = content::parseDeckKind(q.value(QStringLiteral("kind")).toString(QStringLiteral("dua")));
            auto deck = kind ? wall_.library().open(*kind, q.value(QStringLiteral("id")).toString()) : common::Result<content::Deck>(common::Error{"testhost.kind", ""});
            if (deck.ok()) r = s.openDeck(std::move(deck).value());
            else r.outcome = appstate::Outcome::Rejected;
        } else {
            r.outcome = appstate::Outcome::Rejected;
        }
        ok = r.accepted();
    } else if (cmd == QLatin1String("busy")) {
        wall_.setAccepting(!q.value(QStringLiteral("on")).toBool());
    } else if (cmd == QLatin1String("imams")) {
        QStringList names;
        for (const QJsonValue& v : q.value(QStringLiteral("list")).toArray()) names << v.toString();
        ok = wall_.config().update([&](config::Config& c) { c.imamList = names; }).ok();
    } else if (cmd == QLatin1String("clockWarning")) {
        wall_.setClockWarning(q.value(QStringLiteral("value")).toString(QStringLiteral("none")));
        server.refreshDashboard();
    } else if (cmd == QLatin1String("clock.advance")) {
        wall_.advance(static_cast<qint64>(q.value(QStringLiteral("ms")).toDouble()));
    } else if (cmd == QLatin1String("addresses")) {
        addresses_.clear();
        for (const QJsonValue& v : q.value(QStringLiteral("list")).toArray()) addresses_.append(QHostAddress(v.toString()));
        server.checkAddresses();
    } else if (cmd == QLatin1String("gauges.reset")) {
        longestStallMs_ = 0;
        peakObjects_ = 0;
        sinceBeat_.restart();
    } else {
        ok = false;
        error = QStringLiteral("unknown cmd");
    }
    QJsonObject out = status();
    out.insert(QStringLiteral("ok"), ok);
    if (!error.isEmpty()) out.insert(QStringLiteral("error"), error);
    return out;
}

QJsonObject Control::status() const {
    const remote::RemoteServer& server = wall_.server();
    QJsonObject o;
    o.insert(QStringLiteral("url"), server.url());
    o.insert(QStringLiteral("urls"), QJsonArray::fromStringList(server.urls()));
    o.insert(QStringLiteral("port"), server.port());
    o.insert(QStringLiteral("epoch"), wall_.state().epoch());
    o.insert(QStringLiteral("rev"), wall_.state().rev());

    const remote::PairingView p = server.pairing();
    QJsonObject pairing{{QStringLiteral("open"), p.open}};
    if (p.open) {
        pairing.insert(QStringLiteral("token"), p.token);
        pairing.insert(QStringLiteral("url"), server.pairingUrl());
        pairing.insert(QStringLiteral("code"), p.code);
        pairing.insert(QStringLiteral("attemptsLeft"), p.attemptsLeft);
        pairing.insert(QStringLiteral("tokenExpiresInMs"), p.tokenExpiresInMs);
        pairing.insert(QStringLiteral("codeExpiresInMs"), p.codeExpiresInMs);
        pairing.insert(QStringLiteral("codeBlockedForMs"), p.codeBlockedForMs);
    }
    o.insert(QStringLiteral("pairing"), pairing);

    QJsonArray devices;
    const QSet<QString> connected = server.connectedDevices();
    for (const security::DeviceInfo& d : wall_.secrets().devices()) {
        devices.append(QJsonObject{{QStringLiteral("id"), d.id}, {QStringLiteral("name"), d.name}, {QStringLiteral("connected"), connected.contains(d.id)}});
    }
    o.insert(QStringLiteral("devices"), devices);

    QJsonValue proposal(QJsonValue::Null);
    if (const auto t = server.timeProposal()) {
        proposal = QJsonObject{{QStringLiteral("id"), static_cast<qint64>(t->id)}, {QStringLiteral("deviceId"), t->deviceId}, {QStringLiteral("deviceName"), t->deviceName},
                               {QStringLiteral("proposedUtcMs"), static_cast<qint64>(t->proposedUtc.ms)}, {QStringLiteral("offsetMs"), t->offsetMs}, {QStringLiteral("expiresInMs"), t->expiresInMs}};
    }
    o.insert(QStringLiteral("timeProposal"), proposal);
    o.insert(QStringLiteral("wallUtcMs"), static_cast<qint64>(wall_.timeSource().read().utc.ms));
    o.insert(QStringLiteral("slideshow"), remote::slideshowJson(wall_.state().slideshow(), wall_.fontPercent()));
    o.insert(QStringLiteral("tracker"), remote::trackerJson(wall_.state().tracker().snapshot()));
    o.insert(QStringLiteral("dashboard"), server.dashboard());

    o.insert(QStringLiteral("connections"), server.openConnections());
    const remote::RemoteStats& s = server.stats();
    const auto n = [](quint64 v) { return static_cast<qint64>(v); };
    o.insert(QStringLiteral("stats"),
             QJsonObject{{QStringLiteral("accepted"), n(s.accepted)}, {QStringLiteral("acceptErrors"), n(s.acceptErrors)}, {QStringLiteral("longestStallMs"), longestStallMs_}, {QStringLiteral("peakObjects"), peakObjects_}, {QStringLiteral("refusedPerIp"), n(s.refusedPerIp)}, {QStringLiteral("evictedPreAuth"), n(s.evictedPreAuth)},
                         {QStringLiteral("httpResponses"), n(s.httpResponses)}, {QStringLiteral("upgrades"), n(s.upgrades)}, {QStringLiteral("authOk"), n(s.authOk)},
                         {QStringLiteral("authFailures"), n(s.authFailures)}, {QStringLiteral("authTimeouts"), n(s.authTimeouts)}, {QStringLiteral("ipBackoffs"), n(s.ipBackoffs)},
                         {QStringLiteral("evictedAuthed"), n(s.evictedAuthed)}, {QStringLiteral("replacedAuthed"), n(s.replacedAuthed)}, {QStringLiteral("serverFull"), n(s.serverFull)}, {QStringLiteral("abortedClosing"), n(s.abortedClosing)},
                         {QStringLiteral("commandsRun"), n(s.commandsRun)}, {QStringLiteral("refusedMessages"), n(s.refusedMessages)}, {QStringLiteral("outgoingInvalid"), n(s.outgoingInvalid)}});
    return o;
}

}  // namespace mithnah::testhost
