// A phone: one WebSocket to the server, everything it received (each message checked against the protocol schema), and how it was closed.
// The same client as tests/integration/remote/test_remote_server.cpp uses against the testhost.
#pragma once

#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QWebSocket>

#include "remote/server/protocol.h"

namespace testutil {

class Phone : public QObject {
public:
    explicit Phone(const QString& url) : socket_(url.left(url.size() - 1)) {   // the Origin header: the page's own address
        connect(&socket_, &QWebSocket::textMessageReceived, this, [this](const QString& m) {
            const QByteArray bytes = m.toUtf8();
            if (const auto bad = mithnah::remote::checkServerMessage(bytes)) schemaErrors << *bad;
            inbox.append(QJsonDocument::fromJson(bytes).object());
        });
        // disconnected can arrive before the last message
        connect(&socket_, &QWebSocket::disconnected, this, [this] { QTimer::singleShot(50, this, [this] { closed = true; }); });
        socket_.open(QUrl(QString(url).replace(QLatin1String("http"), QLatin1String("ws")) + QStringLiteral("ws")));
    }
    bool connected() {
        return QTest::qWaitFor([this] { return closed || socket_.state() == QAbstractSocket::ConnectedState; }, 5000) && !closed;
    }
    bool waitClosed() {
        return QTest::qWaitFor([this] { return closed; }, 5000);
    }
    QString send(const QString& type, const QJsonObject& payload = {}) {
        const QString id = QStringLiteral("c%1").arg(++next_);
        const QJsonObject o{{"v", 1}, {"type", type}, {"id", id}, {"payload", payload}};
        socket_.sendTextMessage(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
        return id;
    }
    /// Sends and waits for the one direct reply: "ack", another reply type, an error code, or "" when the connection ended without one.
    QString ask(const QString& type, const QJsonObject& payload = {}, QJsonObject* reply = nullptr) {
        const QString id = send(type, payload);
        QJsonObject r;
        // only bounds a failure: the first city search reads the whole list, about five times slower under ASan
        (void)QTest::qWaitFor([&] { return !(r = replyTo(id)).isEmpty() || closed; }, 30000);
        if (reply) *reply = r.value(QStringLiteral("payload")).toObject();
        const QString t = r.value(QStringLiteral("type")).toString();
        return t == QLatin1String("error") ? r.value(QStringLiteral("payload")).toObject().value(QStringLiteral("code")).toString() : t;
    }
    QJsonObject replyTo(const QString& id) const {
        for (const QJsonObject& m : inbox) {
            if (m.value(QStringLiteral("re")).toString() == id) return m;
        }
        return {};
    }
    int received(const QString& type) const {
        int n = 0;
        for (const QJsonObject& m : inbox) n += m.value(QStringLiteral("type")) == type ? 1 : 0;
        return n;
    }
    /// The payload of the newest message of this type.
    QJsonObject last(const QString& type) const {
        for (int i = inbox.size() - 1; i >= 0; --i) {
            if (inbox.at(i).value(QStringLiteral("type")) == type) return inbox.at(i).value(QStringLiteral("payload")).toObject();
        }
        return {};
    }
    /// The newest dashboard, from a push or a snapshot.
    QJsonObject dashboard() const {
        for (int i = inbox.size() - 1; i >= 0; --i) {
            const QJsonObject d = inbox.at(i).value(QStringLiteral("payload")).toObject().value(QStringLiteral("dashboard")).toObject();
            if (!d.isEmpty()) return d;
        }
        return {};
    }

    QVector<QJsonObject> inbox;
    QStringList schemaErrors;
    bool closed = false;

private:
    QWebSocket socket_;
    int next_ = 0;
};

}  // namespace testutil
