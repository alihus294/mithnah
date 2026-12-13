// remote-testhost: the real remote server without a wall, for tests/integration/remote and tests/e2e. Never shipped.
//
//   remote-testhost --data <dir> [--port 0] [--control 0] [--address 192.168.1.5]... [--pack <content.pack>] [--fast] [--slow-accept-us 1300] [--max-seconds 3600]
//
// Listens on 127.0.0.1 only unless --address adds private addresses of this PC (never picked up automatically). --port 0 and --control 0
// choose free ports. One line goes to stdout when it is ready:
//   REMOTE-TESTHOST READY {"url":"http://127.0.0.1:41233/","port":41233,"control":"http://127.0.0.1:38817/"}
// The same --data folder keeps paired phones, so "reconnect after a restart" is: quit, start again with the same --data and --port.
// --fast shortens the socket timers (head and auth 1.2 s, response 2 s, ping 0.5 s, close linger 0.5 s); every other limit stays the
// README's, and clock.advance (control.h) moves the clocks behind them. --slow-accept-us makes every accept() cost that much more, so
// that clients can connect faster than the server accepts on any machine (on Windows they can anyway).
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTimer>

#include <cstdio>

#include "control.h"

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCommandLineParser args;
    const QCommandLineOption data(QStringLiteral("data"), QStringLiteral("data folder"), QStringLiteral("dir"));
    const QCommandLineOption port(QStringLiteral("port"), QStringLiteral("remote port"), QStringLiteral("n"), QStringLiteral("0"));
    const QCommandLineOption control(QStringLiteral("control"), QStringLiteral("control port"), QStringLiteral("n"), QStringLiteral("0"));
    const QCommandLineOption address(QStringLiteral("address"), QStringLiteral("private address to listen on"), QStringLiteral("ip"));
    const QCommandLineOption pack(QStringLiteral("pack"), QStringLiteral("content pack"), QStringLiteral("file"));
    const QCommandLineOption fast(QStringLiteral("fast"), QStringLiteral("short socket timers"));
    const QCommandLineOption slowAccept(QStringLiteral("slow-accept-us"), QStringLiteral("extra cost of one accept"), QStringLiteral("n"), QStringLiteral("0"));
    const QCommandLineOption maxSeconds(QStringLiteral("max-seconds"), QStringLiteral("exit by itself after"), QStringLiteral("n"), QStringLiteral("3600"));
    args.addOptions({data, port, control, address, pack, fast, slowAccept, maxSeconds});
    if (!args.parse(app.arguments()) || !args.isSet(data) || !args.positionalArguments().isEmpty()) {
        std::fprintf(stderr, "usage: remote-testhost --data <dir> [--port n] [--control n] [--address ip]... [--pack file] [--fast] [--slow-accept-us n] [--max-seconds n]\n");
        return 2;
    }

    QVector<QHostAddress> addresses;
    for (const QString& a : args.values(address)) addresses.append(QHostAddress(a));
    mithnah::testhost::LockableFileOps disk;   // wall {do: locationDecide, outcome: failed} locks config.json for one save
    mithnah::testhost::WallOptions options;
    options.fileOps = &disk;
    options.dataDir = args.value(data);
    options.packPath = args.value(pack);
    options.contentDir = QStringLiteral(MITHNAH_CONTENT_DIR);
    options.remote.port = static_cast<quint16>(args.value(port).toUInt());
    options.remote.addresses = [&addresses] { return addresses; };
    if (args.isSet(fast)) {
        options.remote.limits.headTimeoutMs = 1200;
        options.remote.limits.authTimeoutMs = 1200;
        options.remote.limits.servedTimeoutMs = 2000;
        options.remote.limits.pingIntervalMs = 500;
        options.remote.limits.closeLingerMs = 500;
    }
    QString error;
    const std::unique_ptr<mithnah::testhost::FakeWall> wall = mithnah::testhost::FakeWall::create(options, error);
    if (!wall) {
        std::fprintf(stderr, "remote-testhost: %s\n", qPrintable(error));
        return 1;
    }
    mithnah::testhost::Control door(*wall, addresses, &disk);
    if (!door.listen(static_cast<quint16>(args.value(control).toUInt()))) {
        std::fprintf(stderr, "remote-testhost: control port in use\n");
        return 1;
    }
    door.watchAccepts(args.value(slowAccept).toInt());
    QObject::connect(&door, &mithnah::testhost::Control::quitRequested, &app, &QCoreApplication::quit, Qt::QueuedConnection);
    QTimer::singleShot(args.value(maxSeconds).toInt() * 1000, &app, &QCoreApplication::quit);

    const QJsonObject ready{{QStringLiteral("url"), wall->server().url()},
                            {QStringLiteral("port"), wall->server().port()},
                            {QStringLiteral("control"), QStringLiteral("http://127.0.0.1:%1/").arg(door.port())}};
    std::printf("REMOTE-TESTHOST READY %s\n", QJsonDocument(ready).toJson(QJsonDocument::Compact).constData());
    std::fflush(stdout);
    return app.exec();
}
