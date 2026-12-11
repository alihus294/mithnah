// hello-wall: Phase 0b footprint spike for the Mithnah rebuild.
// Fullscreen frameless QWidget painted with QPainter (software): ticking clock with lateness
// measurement, scrolling marquee, one Arabic slide with tashkeel, optional WebSocket echo.
#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFontMetrics>
#include <QHostAddress>
#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QTextStream>
#include <QTimer>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QWidget>

namespace {

const QString kSlide = QStringLiteral(
    "اللَّهُمَّ صَلِّ "
    "عَلَى مُحَمَّدٍ "
    "وَآلِ مُحَمَّدٍ");
const QString kMarquee = QStringLiteral(
    "بِسْمِ اللَّهِ "
    "الرَّحْمَٰنِ "
    "الرَّحِيمِ   ✦   "
    "مَسْجِدُ مِثْنَه   "
    "✦   الصَّلَاةُ "
    "خَيْرٌ مِنَ "
    "النَّوْمِ   ✦   ");

QFont arabicFont(int px, bool bold) {
    QFont f;
    f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Tahoma"), QStringLiteral("Arial"),
                   QStringLiteral("DejaVu Sans")});
    f.setPixelSize(px);
    f.setBold(bold);
    return f;
}

QElapsedTimer g_process;
qint64 shownMs = 0;     // process start -> end of QWidget::show()  // started at the top of main(): startup latency is reported separately from tick lateness

class Wall : public QWidget {
public:
    Wall(const QString& tickLogPath) : tickLog_(tickLogPath), tickLogPath_(tickLogPath) {
        setWindowTitle(QStringLiteral("hello-wall"));
        setWindowFlags(Qt::FramelessWindowHint);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAutoFillBackground(false);
        setLayoutDirection(Qt::RightToLeft);
        if (!tickLogPath.isEmpty() && tickLog_.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            tickLog_.write("seq,expected_ms,actual_ms,late_ms\n");
        }
        clock_.start();
        // Ticking starts after the first paint (see paintEvent): the first paint includes the font database / shaping
        // warm-up, which is a startup cost (reported as <tick-log>.startup), not clock jitter. Fallback if never painted.
        QTimer::singleShot(10000, this, [this] { startTicking(); });
        marqueeTimer_.setTimerType(Qt::CoarseTimer);
        marqueeTimer_.setInterval(33);
        QObject::connect(&marqueeTimer_, &QTimer::timeout, this, [this] { update(marqueeRect()); });
        marqueeTimer_.start();
    }

    // Written at exit: how often and how long the wall repainted (explains idle CPU), plus the tick summary.
    void writeExitStats() const {
        if (tickLogPath_.isEmpty()) return;
        QFile f(tickLogPath_ + QStringLiteral(".exit"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            f.write(QStringLiteral("paints=%1\npaint_total_ms=%2\nticks=%3\nmax_late_ms=%4\n").arg(paintCount_).arg(paintMs_).arg(seq_).arg(maxLate_).toUtf8());
    }

protected:
    void resizeEvent(QResizeEvent*) override { marqueePix_ = QPixmap(); }

    void paintEvent(QPaintEvent* ev) override {
        QElapsedTimer whole;
        whole.start();
        QPainter p(this);
        p.setClipRegion(ev->region());
        const int w = width(), h = height();
        QElapsedTimer sec;
        sec.start();
        QStringList info;
        auto mark = [&](const char* name) { if (!firstPaintDone_) info << QStringLiteral("paint_%1_ms=%2").arg(QLatin1String(name)).arg(sec.restart()); };
        QLinearGradient g(0, 0, 0, h);
        g.setColorAt(0, QColor(0x0b, 0x2a, 0x3a));
        g.setColorAt(1, QColor(0x07, 0x14, 0x1c));
        p.fillRect(rect(), g);

        // Clock
        p.setPen(QColor(0xf4, 0xe3, 0xa1));
        p.setFont(arabicFont(h * 18 / 100, true));
        p.drawText(QRect(0, h / 20, w, h * 22 / 100), Qt::AlignCenter,
                   QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));

        mark("clock");

        // Slide card with tashkeel
        const QRect card(w / 10, h * 32 / 100, w * 8 / 10, h * 40 / 100);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(QColor(255, 255, 255, 24));
        p.setPen(QPen(QColor(0xf4, 0xe3, 0xa1, 120), 2));
        p.drawRoundedRect(card, 24, 24);
        p.setPen(Qt::white);
        p.setFont(arabicFont(h * 9 / 100, false));
        p.drawText(card.adjusted(30, 20, -30, -20), Qt::AlignCenter | Qt::TextWordWrap, kSlide);

        mark("slide");

        // Tick statistics (drift measurement made visible)
        p.setPen(QColor(0x9a, 0xb0, 0xb8));
        QFont sf = arabicFont(qMax(14, h / 45), false);
        p.setFont(sf);
        p.setLayoutDirection(Qt::LeftToRight);
        p.drawText(QRect(16, h * 74 / 100, w - 32, h * 8 / 100), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("ticks %1  last late %2 ms  max late %3 ms")
                       .arg(seq_).arg(lastLate_).arg(maxLate_));

        mark("stats");

        // Marquee strip
        const QRect strip = marqueeRect();
        p.fillRect(strip, QColor(0x14, 0x3d, 0x52));
        ensureMarqueePixmap(strip.height());
        const int pw = marqueePix_.width();
        if (pw > 0) {
            const int off = int((clock_.elapsed() * 90 / 1000) % pw);  // 90 px/s
            p.setClipRect(strip);
            for (int x = -off; x < w; x += pw)
                p.drawPixmap(x, strip.top(), marqueePix_);
        }
        p.end();
        mark("marquee");
        ++paintCount_;
        paintMs_ += whole.elapsed();
        if (!firstPaintDone_) {
            firstPaintDone_ = true;
            const qint64 ms = g_process.elapsed();
            if (!tickLogPath_.isEmpty()) {
                QFile f(tickLogPath_ + QStringLiteral(".startup"));
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                    f.write(QStringLiteral("first_paint_ms=%1\nshown_ms=%2\n%3\n").arg(ms).arg(shownMs).arg(info.join(QLatin1Char('\n'))).toUtf8());
            }
            QTimer::singleShot(0, this, [this] { startTicking(); });
        }
    }

private:
    QRect marqueeRect() const { return QRect(0, height() - height() * 9 / 100, width(), height() * 9 / 100); }

    void ensureMarqueePixmap(int hgt) {
        if (!marqueePix_.isNull()) return;
        const QFont f = arabicFont(hgt * 6 / 10, false);
        const QFontMetrics fm(f);
        const int tw = fm.horizontalAdvance(kMarquee) + 40;
        QPixmap pm(tw, hgt);
        pm.fill(Qt::transparent);
        QPainter mp(&pm);
        mp.setFont(f);
        mp.setPen(QColor(0xf4, 0xe3, 0xa1));
        mp.setLayoutDirection(Qt::RightToLeft);
        mp.drawText(QRect(0, 0, tw, hgt), Qt::AlignCenter, kMarquee);
        marqueePix_ = pm;
    }

    void startTicking() {
        if (ticking_) return;
        ticking_ = true;
        scheduleTick();
    }

    void scheduleTick() {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        expected_ = (now / 1000 + 1) * 1000;
        QTimer::singleShot(int(expected_ - now), Qt::PreciseTimer, this, [this] { onTick(); });
    }

    void onTick() {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        lastLate_ = now - expected_;
        maxLate_ = qMax(maxLate_, lastLate_);
        ++seq_;
        if (tickLog_.isOpen()) {
            tickLog_.write(QStringLiteral("%1,%2,%3,%4\n").arg(seq_).arg(expected_).arg(now).arg(lastLate_).toUtf8());
            tickLog_.flush();
        }
        scheduleTick();
        update(QRect(0, 0, width(), height() * 82 / 100));
    }

    QFile tickLog_;
    QString tickLogPath_;
    bool firstPaintDone_ = false, ticking_ = false;
    qint64 paintCount_ = 0, paintMs_ = 0;
    QElapsedTimer clock_;
    QTimer marqueeTimer_;
    QPixmap marqueePix_;
    qint64 expected_ = 0, lastLate_ = 0, maxLate_ = 0;
    int seq_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    g_process.start();
    QApplication app(argc, argv);
    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("Mithnah hello-wall footprint spike"));
    cli.addHelpOption();
    QCommandLineOption oShot(QStringLiteral("screenshot"), QStringLiteral("Save a PNG of the wall after ~1.5 s."), QStringLiteral("png"));
    QCommandLineOption oExit(QStringLiteral("exit-after"), QStringLiteral("Quit cleanly after N seconds."), QStringLiteral("s"));
    QCommandLineOption oTick(QStringLiteral("tick-log"), QStringLiteral("Write per-tick lateness (ms) CSV."), QStringLiteral("file"));
    QCommandLineOption oWs(QStringLiteral("ws-port"), QStringLiteral("Start a localhost WebSocket echo server."), QStringLiteral("port"));
    QCommandLineOption oSize(QStringLiteral("size"), QStringLiteral("Frameless fixed-size window WxH instead of fullscreen (e.g. 1920x1080)."), QStringLiteral("WxH"));
    cli.addOptions({oShot, oExit, oTick, oWs, oSize});
    cli.process(app);

    Wall wall(cli.value(oTick));
    if (cli.isSet(oSize)) {
        const QStringList wh = cli.value(oSize).split(QLatin1Char('x'));
        const int w = wh.value(0).toInt(), h = wh.value(1).toInt();
        if (w < 320 || h < 240) {
            QTextStream(stderr) << "bad --size\n";
            return 2;
        }
        wall.resize(w, h);
        wall.show();
    } else {
        wall.showFullScreen();
    }

    shownMs = g_process.elapsed();
    QWebSocketServer wsServer(QStringLiteral("hello-wall"), QWebSocketServer::NonSecureMode);
    if (cli.isSet(oWs)) {
        const quint16 port = quint16(cli.value(oWs).toUInt());
        QObject::connect(&wsServer, &QWebSocketServer::newConnection, &wsServer, [&wsServer] {
            QWebSocket* s = wsServer.nextPendingConnection();
            QObject::connect(s, &QWebSocket::textMessageReceived, s, [s](const QString& m) { s->sendTextMessage(m); });
            QObject::connect(s, &QWebSocket::binaryMessageReceived, s, [s](const QByteArray& m) { s->sendBinaryMessage(m); });
            QObject::connect(s, &QWebSocket::disconnected, s, &QObject::deleteLater);
        });
        if (!wsServer.listen(QHostAddress::LocalHost, port)) {
            QTextStream(stderr) << "ws listen failed: " << wsServer.errorString() << "\n";
            return 3;
        }
    }

    if (cli.isSet(oShot)) {
        const QString path = cli.value(oShot);
        QTimer::singleShot(1500, &wall, [&wall, path] {
            if (!wall.grab().save(path, "PNG")) QTextStream(stderr) << "screenshot save failed: " << path << "\n";
        });
    }
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &wall, [&wall] { wall.writeExitStats(); });
    if (cli.isSet(oExit)) QTimer::singleShot(int(cli.value(oExit).toDouble() * 1000), &app, &QApplication::quit);
    return app.exec();
}
