// The wall widget on the offscreen platform: repaint regions, the banner's timers (marquee, auto-hide, hover, close button), the logo file.
#include <QtTest>

#include <QApplication>
#include <QImage>
#include <QPaintEvent>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "fonts/font_set.h"
#include "wall/wall_widget.h"
#include "wall_rig.h"

using namespace mithnah;
using namespace mithnah::wall;
using namespace walltest;

namespace {

/// Records the rectangles of every paint event.
class PaintRecorder : public QObject {
public:
    explicit PaintRecorder(QWidget* w) { w->installEventFilter(this); }
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::Paint) rects.push_back(static_cast<QPaintEvent*>(e)->region().boundingRect());
        return false;
    }
    qint64 area() const {
        QRegion r;
        for (const QRect& x : rects) r += x;
        qint64 a = 0;
        for (const QRect& x : r) a += qint64(x.width()) * x.height();
        return a;
    }
    void clear() { rects.clear(); }
    QVector<QRect> rects;
};

void settle(QWidget* w) {
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    QCoreApplication::processEvents();
    Q_UNUSED(w);
}

void writeLogo(const QString& path, int w, int h, const QColor& c) {
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(c);
    QVERIFY(img.save(path, "PNG"));
}

config::Config bannerConfig(int autoHide, const QString& text = QStringLiteral("اجتماع بعد صلاة المغرب")) {
    config::Config c = najafConfig();
    c.features.announcementBanner = true;
    c.announcementText = text;
    c.announcementAutoHideSeconds = autoHide;
    return c;
}

struct Fixture {
    explicit Fixture(common::UtcMs t, const config::Config& cfg = najafConfig(), const QString& logo = QString(), QSize size = QSize(1280, 720))
        : rig(t, 10800, cfg) {
        controller = rig.make();
        widget = std::make_unique<WallWidget>(controller.get(), &rig.theme, logo);
        widget->resize(size);
        controller->start();
        widget->show();
        QVERIFY(QTest::qWaitForWindowExposed(widget.get()));
        settle(widget.get());
    }
    Rig rig;
    std::unique_ptr<WallController> controller;
    std::unique_ptr<WallWidget> widget;
};

}  // namespace

class TestWallWidget : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    /// An idle wall repaints only what changed: one clock-sized region a minute, one pill a second near a prayer.
    void idleWallRepaintsOnlyWhatChanged() {
        Fixture f(baghdadUtc(2027, 3, 15, 8, 0, 0));
        QVERIFY(!f.widget->marqueeRunning());
        QCOMPARE(f.widget->autoHideDelayMs(), -1);
        PaintRecorder rec(f.widget.get());
        const qint64 total = qint64(f.widget->width()) * f.widget->height();

        QString clockBefore = f.controller->state().clockTime;
        qint64 worst = 0;
        int ticks = 0;
        while (f.controller->state().clockTime == clockBefore && ticks++ < 5) {   // up to the next minute
            rec.clear();
            advance(f.rig, *f.controller);
            settle(f.widget.get());
            worst = std::max(worst, rec.area());
        }
        QVERIFY(f.controller->state().clockTime != clockBefore);
        QVERIFY2(worst > 0, "a changed minute must repaint something");
        QVERIFY2(worst < total / 3, qPrintable(QStringLiteral("repainted %1 of %2 px for a minute").arg(worst).arg(total)));
        QVERIFY(!f.widget->marqueeRunning());   // no banner: no marquee timer

        // last minutes before a prayer: one pill a second
        const qint64 nextAt = f.controller->state().nextAtMs;
        f.rig.clock.setUtc(common::UtcMs{nextAt - 5 * 60000 - 500});
        f.controller->tick();
        settle(f.widget.get());
        qint64 secondWorst = 0;
        int secondsSeen = 0;
        for (int i = 0; i < 6; ++i) {
            const QString clock = f.controller->state().clockTime;
            rec.clear();
            advance(f.rig, *f.controller);
            settle(f.widget.get());
            if (f.controller->state().clockTime != clock) continue;   // a minute turn repaints the clock as well (checked above)
            secondWorst = std::max(secondWorst, rec.area());
            ++secondsSeen;
        }
        QVERIFY(secondsSeen >= 4);
        QVERIFY(secondWorst > 0);
        QVERIFY2(secondWorst < total / 4, qPrintable(QStringLiteral("repainted %1 of %2 px for a countdown second").arg(secondWorst).arg(total)));
    }

    void paintsSomethingAtEverySizeAndTheWidgetEqualsThePainter() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), najafConfig(), QString(), sz);
            const QImage img = f.widget->grab().toImage();
            QCOMPARE(img.size(), sz);
            QSet<QRgb> colours;
            for (int y = 0; y < img.height(); y += 7)
                for (int x = 0; x < img.width(); x += 7) colours.insert(img.pixel(x, y));
            QVERIFY(colours.size() > 40);
            QVERIFY2(f.widget->painter().overflows().isEmpty(), "unexpected overflow report without reporting enabled");
        }
    }

    void bannerMarqueeRunsOnlyWhileVisibleAndAutoHides() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(1));
        QVERIFY(f.widget->banner().visible());
        QVERIFY(f.widget->marqueeRunning());
        QVERIFY(f.widget->autoHideDelayMs() > 0 && f.widget->autoHideDelayMs() <= 1100);
        QVERIFY(!f.widget->layout().banner.isEmpty());
        PaintRecorder rec(f.widget.get());
        QTest::qWait(200);
        QVERIFY2(!rec.rects.isEmpty(), "the marquee repaints");
        for (const QRect& r : rec.rects) QVERIFY(f.widget->layout().banner.toAlignedRect().adjusted(-4, -4, 4, 4).contains(r));   // only the banner
        QTRY_VERIFY_WITH_TIMEOUT(!f.widget->banner().visible(), 4000);
        QVERIFY(!f.widget->marqueeRunning());
        QCOMPARE(f.widget->autoHideDelayMs(), -1);
        QVERIFY(f.widget->layout().banner.isEmpty());   // the rows moved back up
        rec.clear();
        QTest::qWait(150);
        settle(f.widget.get());
        QVERIFY2(rec.rects.isEmpty(), "nothing repaints once the banner is gone");
    }

    void theCloseButtonDismissesUntilTheTextChanges() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(0));
        QVERIFY(f.widget->banner().visible());
        QCOMPARE(f.widget->autoHideDelayMs(), -1);   // auto-hide 0: never
        const QPoint close = f.widget->layout().bannerClose.center().toPoint();
        QTest::mouseClick(f.widget.get(), Qt::LeftButton, Qt::NoModifier, close);
        QVERIFY(!f.widget->banner().visible());
        QVERIFY(!f.widget->marqueeRunning());
        QVERIFY(f.widget->layout().banner.isEmpty());
        // an unrelated config change does not bring it back
        QVERIFY(f.rig.store.update([](config::Config& c) { c.mosqueName = QStringLiteral("مسجد آخر"); }).ok());
        QVERIFY(!f.widget->banner().visible());
        // another text does
        QVERIFY(f.rig.store.update([](config::Config& c) { c.announcementText = QStringLiteral("إعلان جديد"); }).ok());
        QVERIFY(f.widget->banner().visible());
        QVERIFY(f.widget->marqueeRunning());
        // the feature switched off hides it and stops the timer
        QVERIFY(f.rig.store.update([](config::Config& c) { c.features.announcementBanner = false; }).ok());
        QVERIFY(!f.widget->banner().visible());
        QVERIFY(!f.widget->marqueeRunning());
    }

    void hoveringPausesTheMarqueeAndTheAutoHide() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(30));
        QVERIFY(f.widget->marqueeRunning());
        const int armed = f.widget->autoHideDelayMs();
        QVERIFY(armed > 29000 && armed <= 31000);
        const QPoint inside = f.widget->layout().bannerText.center().toPoint();
        QTest::mouseMove(f.widget.get(), inside);
        QTRY_VERIFY(f.widget->banner().paused());
        QVERIFY(!f.widget->marqueeRunning());
        QCOMPARE(f.widget->autoHideDelayMs(), -1);
        QTest::mouseMove(f.widget.get(), QPoint(5, f.widget->height() - 5));
        QTRY_VERIFY(!f.widget->banner().paused());
        QVERIFY(f.widget->marqueeRunning());
        QVERIFY(f.widget->autoHideDelayMs() > 0);
    }

    void theLogoFileLoadsReloadsAndIsLimited() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString logo = dir.filePath(QStringLiteral("logo.png"));
        Fixture none(baghdadUtc(2027, 3, 15, 10, 0, 0), najafConfig(), logo);
        QVERIFY(!none.widget->hasLogo());
        QVERIFY(none.widget->layout().logo.isEmpty());
        // dropped in while running: the next config change picks it up
        writeLogo(logo, 200, 200, QColor(30, 120, 110));
        QVERIFY(none.rig.store.update([](config::Config& c) { c.supportContact = QStringLiteral("x"); }).ok());
        QVERIFY(none.widget->hasLogo());
        QVERIFY(!none.widget->layout().logo.isEmpty());
        // replaced by a different file: reloaded; removed: gone
        writeLogo(logo, 120, 80, QColor(200, 100, 20));
        QVERIFY(none.rig.store.update([](config::Config& c) { c.supportContact = QStringLiteral("y"); }).ok());
        QVERIFY(none.widget->hasLogo());
        QVERIFY(QFile::remove(logo));
        QVERIFY(none.rig.store.update([](config::Config& c) { c.supportContact = QStringLiteral("z"); }).ok());
        QVERIFY(!none.widget->hasLogo());

        // limits: not an image, too many pixels, a huge file
        QFile bad(logo);
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not a png at all");
        bad.close();
        QVERIFY(loadLogo(logo).isNull());
        writeLogo(logo, 4100, 8, Qt::red);
        QVERIFY2(loadLogo(logo).isNull(), "wider than 4096 px is refused");
        writeLogo(logo, 64, 64, Qt::red);
        QVERIFY(!loadLogo(logo).isNull());
        QVERIFY(loadLogo(dir.filePath(QStringLiteral("missing.png"))).isNull());
    }

    void aNewDayRepaintsEverythingTheThemeChanged() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0));
        PaintRecorder rec(f.widget.get());
        f.rig.clock.setUtc(baghdadUtc(2027, 3, 9, 10, 0, 0));   // Eid: another look
        f.controller->tick();
        settle(f.widget.get());
        const qint64 total = qint64(f.widget->width()) * f.widget->height();
        QVERIFY(rec.area() >= total * 9 / 10);
        QVERIFY(f.rig.theme.occasion() == theme::Occasion::Eid);
    }
};

QTEST_MAIN(TestWallWidget)
#include "test_wall_widget.moc"
