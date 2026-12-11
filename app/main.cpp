// Mithnah wall: Phase 1 skeleton (promoted from spikes/hello-wall). Fullscreen frameless QWidget painted with QPainter (software):
// ticking clock with lateness measurement, scrolling marquee, one Arabic slide with tashkeel.
// Font rendering is pinned explicitly: FreeType engine (Windows platform option) and hinting off (default application font).
#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QRawFont>
#include <QResizeEvent>
#include <QTextStream>
#include <QTimer>
#include <QWidget>

#include <private/qfontengine_p.h>
#include <private/qrawfont_p.h>

#include <cstring>
#include <vector>

#include "mithnah/version.h"

namespace {

const QString kSlide = QStringLiteral(
    "اللَّهُمَّ صَلِّ "
    "عَلَى مُحَمَّدٍ "
    "وَآلِ مُحَمَّدٍ");
const QString kMarquee = QStringLiteral(
    "بِسْمِ اللَّهِ "
    "الرَّحْمَٰنِ "
    "الرَّحِيمِ   ·   "
    "مَسْجِدُ مِثْنَه   "
    "·   الصَّلَاةُ "
    "خَيْرٌ مِنَ "
    "النَّوْمِ   ·   ");

QFont arabicFont(int px, bool bold) {
    QFont f;
    f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Tahoma"), QStringLiteral("Arial"), QStringLiteral("DejaVu Sans")});
    f.setPixelSize(px);
    f.setBold(bold);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

const char* engineName(QFontEngine::Type t) {
    switch (t) {
        case QFontEngine::Box: return "Box";
        case QFontEngine::Multi: return "Multi";
        case QFontEngine::Win: return "Win(GDI)";
        case QFontEngine::DirectWrite: return "DirectWrite";
        case QFontEngine::Freetype: return "Freetype";
        case QFontEngine::QPF2: return "QPF2";
        default: return "Other";
    }
}

// Which font engine actually serves the wall's text. A silent fallback to GDI/DirectWrite must be visible, not assumed.
QString activeFontEngine(const QFont& f) {
    const QRawFont raw = QRawFont::fromFont(f);
    QFontEngine* fe = QRawFontPrivate::get(raw)->fontEngine;
    if (!fe) return QStringLiteral("none");
    if (fe->type() == QFontEngine::Multi) fe = static_cast<QFontEngineMulti*>(fe)->engine(0);
    return QString::fromLatin1(engineName(fe->type()));
}

QString hintingName(QFont::HintingPreference h) {
    switch (h) {
        case QFont::PreferNoHinting: return QStringLiteral("none");
        case QFont::PreferVerticalHinting: return QStringLiteral("vertical");
        case QFont::PreferFullHinting: return QStringLiteral("full");
        default: return QStringLiteral("default");
    }
}

QElapsedTimer g_process;
qint64 g_shownMs = 0;  // process start -> end of QWidget::show(); startup latency is reported separately from tick lateness

class Wall : public QWidget {
public:
    explicit Wall(const QString& tickLogPath) : tickLog_(tickLogPath), tickLogPath_(tickLogPath) {
        setWindowTitle(QStringLiteral("Mithnah"));
        setWindowFlags(Qt::FramelessWindowHint);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAutoFillBackground(false);
        setLayoutDirection(Qt::RightToLeft);
        if (!tickLogPath.isEmpty() && tickLog_.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            tickLog_.write("seq,expected_ms,actual_ms,late_ms\n");
        clock_.start();
        // Ticking starts after the first paint (see paintEvent): the first paint includes the font database / shaping warm-up,
        // which is a startup cost (reported as <tick-log>.startup), not clock jitter. Fallback if never painted.
        QTimer::singleShot(10000, this, [this] { startTicking(); });
        marqueeTimer_.setTimerType(Qt::CoarseTimer);
        marqueeTimer_.setInterval(33);
        QObject::connect(&marqueeTimer_, &QTimer::timeout, this, [this] { update(marqueeRect()); });
        marqueeTimer_.start();
    }

    // Save a PNG of the wall 0.5 s after the first completed paint (not after show(): the first paint can take seconds on a cold machine).
    void screenshotAfterFirstPaint(const QString& path) { screenshotPath_ = path; }
    // Quit N seconds after the first completed paint (tests: the first paint can take 20 s on a cold Windows machine).
    void quitAfterFirstPaint(double seconds) { quitAfterPaintMs_ = int(seconds * 1000); }

    // Written at exit: how often and how long the wall repainted (explains idle CPU), plus the tick summary.
    void writeExitStats() const {
        if (tickLogPath_.isEmpty()) return;
        QFile f(tickLogPath_ + QStringLiteral(".exit"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            f.write(QStringLiteral("paints=%1\npaint_total_ms=%2\nticks=%3\nmax_late_ms=%4\nscreenshot=%5\n")
                        .arg(paintCount_).arg(paintMs_).arg(seq_).arg(maxLate_)
                        .arg(screenshotPath_.isEmpty() ? QStringLiteral("none") : (screenshotOk_ ? QStringLiteral("ok") : QStringLiteral("failed")))
                        .toUtf8());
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
        auto mark = [&](const char* name) {
            if (!firstPaintDone_) info << QStringLiteral("paint_%1_ms=%2").arg(QLatin1String(name)).arg(sec.restart());
        };
        QLinearGradient g(0, 0, 0, h);
        g.setColorAt(0, QColor(0x0b, 0x2a, 0x3a));
        g.setColorAt(1, QColor(0x07, 0x14, 0x1c));
        p.fillRect(rect(), g);

        p.setPen(QColor(0xf4, 0xe3, 0xa1));
        p.setFont(arabicFont(h * 18 / 100, true));
        p.drawText(QRect(0, h / 20, w, h * 22 / 100), Qt::AlignCenter, QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));
        mark("clock");

        const QRect card(w / 10, h * 32 / 100, w * 8 / 10, h * 40 / 100);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(QColor(255, 255, 255, 24));
        p.setPen(QPen(QColor(0xf4, 0xe3, 0xa1, 120), 2));
        p.drawRoundedRect(card, 24, 24);
        p.setPen(Qt::white);
        p.setFont(arabicFont(h * 9 / 100, false));
        p.drawText(card.adjusted(30, 20, -30, -20), Qt::AlignCenter | Qt::TextWordWrap, kSlide);
        mark("slide");

        p.setPen(QColor(0x9a, 0xb0, 0xb8));
        p.setFont(arabicFont(qMax(14, h / 45), false));
        p.setLayoutDirection(Qt::LeftToRight);
        p.drawText(QRect(16, h * 74 / 100, w - 32, h * 8 / 100), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("v%1  ticks %2  last late %3 ms  max late %4 ms")
                       .arg(QLatin1String(mithnah::versionString())).arg(seq_).arg(lastLate_).arg(maxLate_));
        mark("stats");

        const QRect strip = marqueeRect();
        p.fillRect(strip, QColor(0x14, 0x3d, 0x52));
        ensureMarqueePixmap(strip.height());
        const int pw = marqueePix_.width();
        if (pw > 0) {
            const int off = int((clock_.elapsed() * 90 / 1000) % pw);  // 90 px/s
            p.setClipRect(strip);
            for (int x = -off; x < w; x += pw) p.drawPixmap(x, strip.top(), marqueePix_);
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
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                    const QFont probe = arabicFont(h * 9 / 100, false);
                    f.write(QStringLiteral("first_paint_ms=%1\nshown_ms=%2\n%3\nengine=%4\nhinting=%5\nplatform=%6\nversion=%7\ngit_rev=%8\n")
                                .arg(ms).arg(g_shownMs).arg(info.join(QLatin1Char('\n'))).arg(activeFontEngine(probe))
                                .arg(hintingName(QApplication::font().hintingPreference())).arg(QGuiApplication::platformName())
                                .arg(QLatin1String(mithnah::versionString())).arg(QLatin1String(mithnah::gitRevision()))
                                .toUtf8());
                }
            }
            QTimer::singleShot(0, this, [this] { startTicking(); });
            if (quitAfterPaintMs_ > 0) QTimer::singleShot(quitAfterPaintMs_, qApp, &QCoreApplication::quit);
            if (!screenshotPath_.isEmpty()) QTimer::singleShot(500, this, [this] { screenshotOk_ = grab().save(screenshotPath_, "PNG"); });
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
    QString screenshotPath_;
    int quitAfterPaintMs_ = 0;
    bool screenshotOk_ = false;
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

    // Pin the font engine BEFORE QApplication exists. Windows: FreeType, so glyph output is identical on Windows 7/10/11 and on
    // the Linux CI (Phase 0 decision 4). Skipped when the caller passed -platform itself (tests/offscreen) or when argv is a test run.
    // Linux uses FreeType through fontconfig by default. argv storage must outlive QApplication.
    std::vector<char*> args(argv, argv + argc);
    static char kPlatformArg[] = "-platform";
    static char kPlatformVal[] = "windows:fontengine=freetype";
#ifdef Q_OS_WIN
    bool platformGiven = !qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "-platform") == 0) platformGiven = true;
    if (!platformGiven) {
        args.push_back(kPlatformArg);
        args.push_back(kPlatformVal);
    }
#else
    (void)kPlatformArg;
    (void)kPlatformVal;
#endif
    args.push_back(nullptr);
    int qtArgc = int(args.size()) - 1;

    QApplication app(qtArgc, args.data());
    app.setApplicationName(QStringLiteral("Mithnah"));
    app.setApplicationVersion(QLatin1String(mithnah::versionString()));
    {  // hinting off, explicitly, for every font that derives from the application font
        QFont f = QApplication::font();
        f.setHintingPreference(QFont::PreferNoHinting);
        QApplication::setFont(f);
    }

    // parse(), not process(): process() shows a modal message box on Windows GUI builds when an option is wrong.
    QCommandLineParser cli;
    QCommandLineOption oShot(QStringLiteral("screenshot"), QStringLiteral("Save a PNG of the wall 0.5 s after the first paint."), QStringLiteral("png"));
    QCommandLineOption oExit(QStringLiteral("exit-after"), QStringLiteral("Quit cleanly after N seconds."), QStringLiteral("s"));
    QCommandLineOption oTick(QStringLiteral("tick-log"), QStringLiteral("Write per-tick lateness (ms) CSV (+ .startup and .exit files)."), QStringLiteral("file"));
    QCommandLineOption oSize(QStringLiteral("size"), QStringLiteral("Frameless fixed-size window WxH instead of fullscreen."), QStringLiteral("WxH"));
    QCommandLineOption oExitPaint(QStringLiteral("exit-after-first-paint"), QStringLiteral("Quit cleanly N seconds after the first paint."), QStringLiteral("s"));
    cli.addOptions({oShot, oExit, oExitPaint, oTick, oSize});
    if (!cli.parse(app.arguments())) {
        QTextStream(stderr) << cli.errorText() << "\n";
        return 2;
    }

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
    g_shownMs = g_process.elapsed();

    if (cli.isSet(oExitPaint)) wall.quitAfterFirstPaint(cli.value(oExitPaint).toDouble());
    if (cli.isSet(oShot)) wall.screenshotAfterFirstPaint(cli.value(oShot));
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &wall, [&wall] { wall.writeExitStats(); });
    if (cli.isSet(oExit)) QTimer::singleShot(int(cli.value(oExit).toDouble() * 1000), &app, &QApplication::quit);
    return app.exec();
}
