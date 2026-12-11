// remote-server: spike 0c. Usage:
//   remote-server --port 8765 [--bind 0.0.0.0] --token T [--allow-host name]... [--ping-ms N] [--head-timeout-ms N]
//                 [--auth-timeout-ms N] [--max-pending N] [--max-clients N]
// Token may also come from env MITHNAH_TOKEN. Prints "LISTENING <port>" on stdout, a STATS json line on stderr at exit.
#include <QCoreApplication>
#include <QHostAddress>
#include <QSocketNotifier>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

#include "RemoteServer.h"

#ifdef Q_OS_UNIX
#include <csignal>
#include <unistd.h>
static int g_sigPipe[2] = {-1, -1};
static void onSignal(int) { const char c = 1; ssize_t r = write(g_sigPipe[1], &c, 1); (void)r; }
#endif

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    quint16 port = 8765;
    QHostAddress bind = QHostAddress::AnyIPv4;
    QByteArray token = qgetenv("MITHNAH_TOKEN");
    QStringList allow;
    RemoteLimits lim;
    for (int i = 1; i < argc; ++i) {
        const QByteArray a = argv[i];
        auto next = [&]() -> QByteArray { return i + 1 < argc ? QByteArray(argv[++i]) : QByteArray(); };
        if (a == "--port") port = next().toUShort();
        else if (a == "--bind") bind = QHostAddress(QString::fromLatin1(next()));
        else if (a == "--token") token = next();
        else if (a == "--allow-host") allow << QString::fromLatin1(next());
        else if (a == "--ping-ms") lim.pingIntervalMs = next().toInt();
        else if (a == "--head-timeout-ms") lim.headTimeoutMs = next().toInt();
        else if (a == "--auth-timeout-ms") lim.authTimeoutMs = next().toInt();
        else if (a == "--max-pending") lim.maxPending = next().toInt();
        else if (a == "--max-clients") lim.maxClients = next().toInt();
        else { fprintf(stderr, "unknown argument %s\n", a.constData()); return 2; }
    }
    if (token.size() < 16) { fprintf(stderr, "token (>= 16 chars) required via --token or MITHNAH_TOKEN\n"); return 2; }

    RemoteServer server(token, allow, lim);
    if (!server.listen(bind, port)) { fprintf(stderr, "listen failed: %s\n", qPrintable(server.errorString())); return 1; }
    printf("LISTENING %u\n", server.serverPort());
    fflush(stdout);

#ifdef Q_OS_UNIX
    if (pipe(g_sigPipe) == 0) {
        QSocketNotifier notifier(g_sigPipe[0], QSocketNotifier::Read);
        QObject::connect(&notifier, &QSocketNotifier::activated, &app, [] { QCoreApplication::quit(); });
        struct sigaction sa = {};
        sa.sa_handler = onSignal;
        sigaction(SIGTERM, &sa, nullptr);
        sigaction(SIGINT, &sa, nullptr);
        const int rc = app.exec();
        fprintf(stderr, "[remote] STATS %s\n", qPrintable(server.statsJson()));
        server.shutdown();
        return rc;
    }
#endif
    const int rc = app.exec();
    fprintf(stderr, "[remote] STATS %s\n", qPrintable(server.statsJson()));
    server.shutdown();
    return rc;
}
