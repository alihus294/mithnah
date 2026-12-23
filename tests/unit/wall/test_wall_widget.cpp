// The wall widget on the offscreen platform: repaint regions, the banner's timers (marquee, auto-hide, hover, close button), the logo file.
#include <QtTest>

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPaintEvent>
#include <QPainter>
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
        if (e->type() == QEvent::Paint) {
            const QRegion r = static_cast<QPaintEvent*>(e)->region();
            rects.push_back(r.boundingRect());
            regions.push_back(r);
        }
        return false;
    }
    qint64 area() const {
        QRegion r;
        for (const QRect& x : rects) r += x;
        qint64 a = 0;
        for (const QRect& x : r) a += qint64(x.width()) * x.height();
        return a;
    }
    void clear() {
        rects.clear();
        regions.clear();
    }
    QVector<QRect> rects;
    QVector<QRegion> regions;
};

void settle() {
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    QCoreApplication::processEvents();
}

/// What the painter draws for the widget's current state, painted straight into an image the way the widget's paintEvent does (same state,
/// layout, palette, banner frame), optionally only inside `clip` (a partial repaint).
struct Shadow {
    Shadow(WallWidget* w, WallController* c, Rig* r) : widget(w), controller(c), rig(r) {}
    void paint(QImage* img, const QRegion& clip = QRegion()) {
        const WallState& st = controller->state();
        const WallLayout layout = computeLayout(layoutInputFor(st, widget->size(), rig->theme.textScale(), widget->banner().visible(), widget->hasLogo()));
        QPainter p(img);
        if (!clip.isEmpty()) p.setClipRegion(clip);
        painter.paint(&p, st, layout, rig->theme.palette(), rig->theme.textScale(), widget->bannerFrame());
    }
    QImage full() {
        QImage img(widget->size(), QImage::Format_RGB32);
        img.fill(Qt::black);
        paint(&img);
        return img;
    }
    /// UX-B6: the same with the unreadable security file taken away (the row stays where the widget has it and is left empty).
    QImage withoutSecurity() {
        const WallState& real = controller->state();
        const WallLayout layout = computeLayout(layoutInputFor(real, widget->size(), rig->theme.textScale(), widget->banner().visible(), widget->hasLogo()));
        WallState st = real;
        st.securityFile = false;
        QImage img(widget->size(), QImage::Format_RGB32);
        img.fill(Qt::black);
        QPainter p(&img);
        painter.paint(&p, st, layout, rig->theme.palette(), rig->theme.textScale(), widget->bannerFrame());
        return img;
    }
    /// The widget's own layout and state, painted with the last update's note taken away: the notice row stays where the widget has it and is left empty.
    /// What the widget shows differs from this only where the note is drawn (D8: a layout that moved would differ everywhere, and hide a painter that draws nothing).
    QImage withoutNote(UpdateNote instead = UpdateNote::None) {
        const WallState& real = controller->state();
        const WallLayout layout = computeLayout(layoutInputFor(real, widget->size(), rig->theme.textScale(), widget->banner().visible(), widget->hasLogo()));
        WallState st = real;
        st.updateNote = instead;
        QImage img(widget->size(), QImage::Format_RGB32);
        img.fill(Qt::black);
        QPainter p(&img);
        painter.paint(&p, st, layout, rig->theme.palette(), rig->theme.textScale(), widget->bannerFrame());
        return img;
    }
    WallWidget* widget;
    WallController* controller;
    Rig* rig;
    WallPainter painter;
};

/// Pixels whose colour differs by more than `threshold` in some channel (and the box around them). The text rasteriser's edge pixels are not
/// bit-stable across repaints of the same state on an opaque RGB32 target (sub-pixel glyph cache), so a stale picture is told apart by strong
/// differences: a glyph at its old place differs by 100+, an anti-aliasing edge by at most a few tens.
int differingPixels(const QImage& a, const QImage& b, QRect* where = nullptr, int threshold = 0, int* maxDiff = nullptr) {
    if (a.size() != b.size()) return -1;
    int n = 0, peak = 0;
    QRect box;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            const int d = std::max({std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))});
            peak = std::max(peak, d);
            if (d > threshold) {
                ++n;
                box = box.united(QRect(x, y, 1, 1));
            }
        }
    if (where) *where = box;
    if (maxDiff) *maxDiff = peak;
    return n;
}

constexpr int kStrongDiff = 64;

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

/// An announcement wider than any banner: it scrolls (a short one stands still, W-8).
QString longAnnouncement() { return QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء، والدعوة عامة للجميع. ").repeated(4).trimmed(); }

struct Fixture {
    explicit Fixture(common::UtcMs t, const config::Config& cfg = najafConfig(), const QString& logo = QString(), QSize size = QSize(1280, 720))
        : rig(t, 10800, cfg) {
        controller = rig.make();
        widget = std::make_unique<WallWidget>(controller.get(), &rig.theme, logo);
        widget->resize(size);
        controller->start();
        widget->show();
        QVERIFY(QTest::qWaitForWindowExposed(widget.get()));
        settle();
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
            settle();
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
        settle();
        qint64 secondWorst = 0;
        int secondsSeen = 0;
        for (int i = 0; i < 6; ++i) {
            const QString clock = f.controller->state().clockTime;
            rec.clear();
            advance(f.rig, *f.controller);
            settle();
            if (f.controller->state().clockTime != clock) continue;   // a minute turn repaints the clock as well (checked above)
            secondWorst = std::max(secondWorst, rec.area());
            ++secondsSeen;
        }
        QVERIFY(secondsSeen >= 4);
        QVERIFY(secondWorst > 0);
        QVERIFY2(secondWorst < total / 4, qPrintable(QStringLiteral("repainted %1 of %2 px for a countdown second").arg(secondWorst).arg(total)));
    }

    /// What the widget puts on the screen is what the painter draws for its state: the widget's own grab equals a direct paint, pixel for pixel.
    void theWidgetsGrabEqualsAPlainPaintAtEverySize() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(0), QString(), sz);
            f.widget->setMonotonic([] { return qint64(7000); });
            settle();
            Shadow shadow(f.widget.get(), f.controller.get(), &f.rig);
            const QImage grabbed = f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
            const QImage direct = shadow.full();
            QRect where;
            int peak = 0;
            const int n = differingPixels(grabbed, direct, &where, kStrongDiff, &peak);
            QVERIFY2(n == 0, qPrintable(QStringLiteral("%1x%2: %3 pixels differ, inside %4,%5 %6x%7")
                                            .arg(sz.width()).arg(sz.height()).arg(n).arg(where.x()).arg(where.y()).arg(where.width()).arg(where.height())));
            QSet<QRgb> colours;
            for (int y = 0; y < grabbed.height(); y += 7)
                for (int x = 0; x < grabbed.width(); x += 7) colours.insert(grabbed.pixel(x, y));
            QVERIFY(colours.size() > 40);   // and it is not blank
        }
    }

    /// D8: the note of the last update gets its row at once and gives it back, on the widget itself (the layout is redone, nothing stale is left): what
    /// the widget shows is what a plain paint of the state shows, with the note, without it, and with it again.
    void theLastUpdateNoteComesAndGoesOnTheWidget() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), najafConfig(), QString(), sz);
            Shadow shadow(f.widget.get(), f.controller.get(), &f.rig);
            const QString why = QStringLiteral("%1x%2").arg(sz.width()).arg(sz.height());
            QVERIFY2(f.widget->layout().restoreWarning.isEmpty(), qPrintable(why));
            const QImage plain = f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
            QImage shown[2];
            int k = 0;
            for (UpdateNote note : {UpdateNote::Updated, UpdateNote::RolledBack}) {
                f.controller->setUpdateNote(note);
                settle();
                QVERIFY2(!f.widget->layout().restoreWarning.isEmpty(), qPrintable(why));
                const QRect row = f.widget->layout().restoreWarning.toAlignedRect();
                const QImage with = f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
                // the same layout with and without the note: the pictures differ in the row, and only there
                QRect where;
                QVERIFY2(differingPixels(with, shadow.withoutNote(), &where, kStrongDiff) > 0, qPrintable(why + QStringLiteral(": the row is empty")));
                QVERIFY2(row.adjusted(-1, -1, 1, 1).contains(where), qPrintable(why + QStringLiteral(": something outside the row differs")));   // 1 px for the antialiasing edge
                int peak = 0;
                QVERIFY2(differingPixels(with, shadow.full(), &where, kStrongDiff, &peak) == 0, qPrintable(why + QStringLiteral(" differs from a plain paint")));
                shown[k++] = with;
                f.controller->setUpdateNote(UpdateNote::None);
                settle();
                QVERIFY2(f.widget->layout().restoreWarning.isEmpty(), qPrintable(why));
                QVERIFY2(differingPixels(f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32), plain, &where, kStrongDiff) == 0, qPrintable(why + QStringLiteral(" left a trace")));
            }
            // the two sentences are two pictures (layout is the same: both fill the one row)
            QRect where;
            QVERIFY2(differingPixels(shown[0], shown[1], &where, kStrongDiff) > 0, qPrintable(why + QStringLiteral(": Updated and RolledBack look alike")));
        }
    }

    /// UX-B6 (ruling 817): the unreadable security file gets the shared notice row at once and gives it back, on the widget itself. What the widget shows is what a plain
    /// paint of the state shows; it differs from the same layout without the row inside the row and nowhere else; and the older-backup warning, which this row
    /// wins, adds nothing to it.
    void theSecurityFileRowComesAndGoesOnTheWidget() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), najafConfig(), QString(), sz);
            Shadow shadow(f.widget.get(), f.controller.get(), &f.rig);
            const QString why = QStringLiteral("%1x%2").arg(sz.width()).arg(sz.height());
            QVERIFY2(f.widget->layout().restoreWarning.isEmpty(), qPrintable(why));
            const QImage plain = f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
            f.controller->setSecurityFile(true);
            settle();
            QVERIFY2(!f.widget->layout().restoreWarning.isEmpty(), qPrintable(why));
            const QRect row = f.widget->layout().restoreWarning.toAlignedRect();
            const QImage with = f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
            QRect where;
            QVERIFY2(differingPixels(with, shadow.withoutSecurity(), &where, kStrongDiff) > 0, qPrintable(why + QStringLiteral(": the row is empty")));
            QVERIFY2(row.adjusted(-1, -1, 1, 1).contains(where), qPrintable(why + QStringLiteral(": something outside the row differs")));   // 1 px for the antialiasing edge
            int peak = 0;
            QVERIFY2(differingPixels(with, shadow.full(), &where, kStrongDiff, &peak) == 0, qPrintable(why + QStringLiteral(" differs from a plain paint")));
            f.controller->setRestoreWarning(true);   // loses to the security row: the same picture
            settle();
            QVERIFY2(differingPixels(f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32), with, &where, kStrongDiff) == 0, qPrintable(why + QStringLiteral(": the older backup showed through")));
            f.controller->setRestoreWarning(false);
            f.controller->setSecurityFile(false);
            settle();
            QVERIFY2(f.widget->layout().restoreWarning.isEmpty(), qPrintable(why));
            QVERIFY2(differingPixels(f.widget->grab().toImage().convertToFormat(QImage::Format_RGB32), plain, &where, kStrongDiff) == 0, qPrintable(why + QStringLiteral(" left a trace")));
        }
    }

    /// Partial repaints leave no stale pixels: replaying only the regions the widget asked to repaint, event after event, gives the same
    /// picture as painting everything from scratch. Covers the minute turn (clock, drift), the countdown seconds, the next-prayer change
    /// (the highlighted cell's glow), maghrib (Hijri date), midnight (Gregorian date), the banner closing and the day's look changing.
    void replayingTheRepaintRegionsEqualsAFullPaint() {
        Fixture f(baghdadUtc(2027, 3, 15, 11, 54, 0), bannerConfig(0));
        f.widget->setMonotonic([] { return qint64(7000); });
        settle();
        PaintRecorder rec(f.widget.get());
        Shadow replay(f.widget.get(), f.controller.get(), &f.rig);
        QImage canvas = replay.full();   // the first paint
        int steps = 0, weakOnly = 0;
        QString firstFailure;
        auto step = [&](const QString& what) {
            settle();
            for (const QRegion& r : rec.regions) replay.paint(&canvas, r);
            const QVector<QRect> painted = rec.rects;
            rec.clear();
            Shadow fresh(f.widget.get(), f.controller.get(), &f.rig);
            const QImage truth = fresh.full();
            QRect where;
            int peak = 0;
            const int strong = differingPixels(canvas, truth, &where, kStrongDiff, &peak);
            ++steps;
            if (strong == 0 && differingPixels(canvas, truth) > 0) ++weakOnly;
            if (strong != 0 && firstFailure.isEmpty()) {
                QStringList rs;
                for (const QRect& r : painted) rs << QStringLiteral("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
                firstFailure = QStringLiteral("%1 (step %2): %3 stale pixels (peak diff %4) inside %5,%6 %7x%8; repainted [%9]")
                                   .arg(what).arg(steps).arg(strong).arg(peak).arg(where.x()).arg(where.y()).arg(where.width()).arg(where.height()).arg(rs.join(QLatin1Char(';')));
                const QString dir = QDir::tempPath() + QStringLiteral("/mithnah-wall-widget");
                QDir().mkpath(dir);
                canvas.save(dir + QStringLiteral("/stale-canvas.png"));
                truth.save(dir + QStringLiteral("/stale-truth.png"));
                firstFailure += QStringLiteral(" images in ") + dir;
            }
            if (strong != 0) canvas = truth;   // continue from the truth so one defect is reported once
        };
        auto runTo = [&](common::UtcMs end, const QString& what, int maxTicks) {
            int ticks = 0;
            while (f.rig.clock.read().utc < end && ticks++ < maxTicks) {
                advance(f.rig, *f.controller);
                step(what);
            }
        };
        const qint64 dhuhr = f.controller->computation().schedule.dhuhr->ms;
        // 11:54 -> past the noon prayer: minute turns, countdown seconds in the last hour, the instant itself (next prayer changes)
        f.rig.clock.setUtc(common::UtcMs{dhuhr - 75000});
        f.controller->tick();
        step(QStringLiteral("jump before dhuhr"));
        runTo(common::UtcMs{dhuhr + 130000}, QStringLiteral("dhuhr"), 400);
        // maghrib: the Hijri date turns
        const common::UtcMs maghrib = *f.controller->computation().maghribToday;
        f.rig.clock.setUtc(common::plusMs(maghrib, -20000));
        f.controller->tick();
        step(QStringLiteral("jump before maghrib"));
        runTo(common::plusMs(maghrib, 70000), QStringLiteral("maghrib"), 200);
        // midnight: the Gregorian date turns and the drift moves
        f.rig.clock.setUtc(baghdadUtc(2027, 3, 15, 23, 58, 30));
        f.controller->tick();
        step(QStringLiteral("jump before midnight"));
        runTo(baghdadUtc(2027, 3, 16, 0, 3, 0), QStringLiteral("midnight"), 20);
        // the banner is closed with its button
        QTest::mouseClick(f.widget.get(), Qt::LeftButton, Qt::NoModifier, f.widget->layout().bannerClose.center().toPoint());
        step(QStringLiteral("banner closed"));
        QVERIFY(!f.widget->banner().visible());
        // another day, another look (Eid): a full repaint
        f.rig.clock.setUtc(baghdadUtc(2027, 3, 9, 10, 0, 0));
        f.controller->tick();
        step(QStringLiteral("eid"));
        QVERIFY2(firstFailure.isEmpty(), qPrintable(firstFailure));
        qInfo("replayed %d repaint steps; %d of them differ from a full paint by anti-aliasing edge pixels only", steps, weakOnly);
        QVERIFY2(steps > 100, qPrintable(QString::number(steps)));
    }

    void bannerMarqueeRunsOnlyWhileVisibleAndAutoHides() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(1, longAnnouncement()));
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
        // The hiding itself asks for ONE repaint (the rows moved up), posted as an UpdateRequest from inside the timer that hid the banner: the
        // condition above can already be true while that event is still queued, and it then arrived inside the quiet window below (CI flake
        // 49039723796, linux-asan). Deliver it first; what must stay quiet is everything after it.
        settle();
        rec.clear();
        QTest::qWait(150);
        settle();
        QVERIFY2(rec.rects.isEmpty(), "nothing repaints once the banner is gone");
    }

    /// Ruling 864 (6), M-G2 D5: an upcoming strip that yielded its room yesterday (the banner and a notice row at 720p hide it, stage 3) is back on the event's
    /// own day. The day changes no row, so only eventToday tells the widget to lay the wall out again (sameInput).
    void aStripHiddenYesterdayIsBackOnItsDay() {
        config::Config cfg = bannerConfig(0);
        cfg.locationSource.reset();   // the default-location row: with the one-line strip of 1.0.6 the banner and one row no longer hide it
        Fixture f(baghdadUtc(2027, 1, 2, 10, 0, 0), cfg);   // the day before the golden scene "shahadah" (2027-01-03); a banner that stays
        f.controller->setRestoreWarning(true);
        settle();
        const WallState& before = f.controller->state();
        QVERIFY2(before.hasEvent && !before.event.today, qPrintable(before.event.title));
        QVERIFY(f.widget->banner().visible());
        QVERIFY2(f.widget->layout().eventStrip.isEmpty() && f.widget->layout().eventHidden, "the upcoming strip yields its room");
        f.rig.clock.setUtc(baghdadUtc(2027, 1, 3, 10, 0, 0));
        f.controller->tick();
        settle();
        const WallState& on = f.controller->state();
        QVERIFY2(on.hasEvent && on.event.today, qPrintable(on.event.title));
        QVERIFY2(!f.widget->layout().eventStrip.isEmpty() && !f.widget->layout().eventHidden, "the strip is back on its day");
        const WallLayout fresh = computeLayout(layoutInputFor(on, f.widget->size(), f.rig.theme.textScale(), f.widget->banner().visible(), f.widget->hasLogo()));
        QVERIFY(f.widget->layout().eventStrip == fresh.eventStrip && f.widget->layout().clock == fresh.clock);   // the widget's layout is not a stale one
    }

    /// Once the tile band has yielded (stage 1 on), the upcoming strip sits one gap above the five times, and the next cell's glow (8 design
    /// px outside its cell) reaches into the strip's repaint margin. Repainting any one group's region alone must leave what a full paint shows:
    /// the row is painted wherever its glow is inside the clip, not only where its cells are (the stale glow at maghrib, step 106).
    void aGroupRepaintedAloneKeepsTheNextCellsGlow() {
        Fixture f(baghdadUtc(2027, 1, 1, 10, 0, 0), bannerConfig(0));   // banner, 1280x720, large, and an event in two days: the strip is shown (kEventStripDays)
        const WallLayout& L = f.widget->layout();
        QVERIFY2(L.tileBand.isEmpty() && !L.eventStrip.isEmpty(), "the tile band has yielded and the strip is shown");
        bool next = false;
        for (const PrayerCell& c : f.controller->state().cells) next = next || c.next;
        QVERIFY(next);
        QVERIFY2(L.prayerRow.top() - L.eventStrip.bottom() < 8 * L.unit + 3, "the glow reaches the strip's repaint margin");
        Shadow shadow(f.widget.get(), f.controller.get(), &f.rig);
        const QImage truth = shadow.full();
        const QPointF drift(f.controller->state().drift.x() * L.unit, f.controller->state().drift.y() * L.unit);
        const QVector<QPair<const char*, QRectF>> groups = {
            {"dates", L.dates}, {"clock", L.clock.translated(drift)}, {"next block", L.nextBlock.united(L.unavailable).translated(drift)},
            {"countdown", L.countdown.translated(drift)}, {"event strip", L.eventStrip}, {"clock zone", L.clockZone}};
        for (const auto& g : groups) {
            QImage canvas = truth;
            shadow.paint(&canvas, QRegion(g.second.adjusted(-3, -3, 3, 3).toAlignedRect()));   // what WallWidget::onState asks for
            QRect where;
            const int stale = differingPixels(canvas, truth, &where, kStrongDiff);
            QVERIFY2(stale == 0, qPrintable(QStringLiteral("%1 repainted alone: %2 stale pixels inside %3,%4 %5x%6")
                                                .arg(QLatin1String(g.first)).arg(stale).arg(where.x()).arg(where.y()).arg(where.width()).arg(where.height())));
        }
    }

    /// W-8: an announcement that fits its banner stands still, drawn once and centred, with no timer; only a longer one scrolls.
    void onlyALongAnnouncementScrolls() {
        for (const QSize sz : {QSize(1280, 720), QSize(1920, 1080)}) {
            Fixture still(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(0), QString(), sz);
            QVERIFY(still.widget->banner().visible());
            QVERIFY(!still.widget->marqueeRunning());
            const WallLayout& L = still.widget->layout();
            WallPainter painter;
            painter.setReportOverflow(true);
            QImage a(sz, QImage::Format_RGB32), b(sz, QImage::Format_RGB32);
            BannerFrame frame = still.widget->bannerFrame();
            for (QImage* img : {&a, &b}) {   // two places of the cycle: the same picture
                frame.phase = img == &a ? 0.1 : 0.6;
                QPainter p(img);
                painter.paint(&p, still.controller->state(), L, theme::paletteFor(theme::Occasion::Normal), 1.25, frame);
            }
            QCOMPARE(a, b);
            QVERIFY2(painter.overflows().isEmpty(), qPrintable(painter.overflows().join(QLatin1Char('\n'))));
            int drawn = 0;
            for (const auto& ink : painter.inks())
                if (ink.first == frame.text) {
                    ++drawn;
                    QVERIFY(std::abs(ink.second.center().x() - L.banner.center().x()) < 8 * L.unit);
                }
            QCOMPARE(drawn, 1);
            Fixture runs(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(0, longAnnouncement()), QString(), sz);
            QVERIFY(runs.widget->marqueeRunning());
        }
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
        QVERIFY(f.rig.store.update([](config::Config& c) { c.announcementText = longAnnouncement(); }).ok());
        QVERIFY(f.widget->banner().visible());
        QVERIFY(f.widget->marqueeRunning());
        // the feature switched off hides it and stops the timer
        QVERIFY(f.rig.store.update([](config::Config& c) { c.features.announcementBanner = false; }).ok());
        QVERIFY(!f.widget->banner().visible());
        QVERIFY(!f.widget->marqueeRunning());
    }

    /// 1.0.6: the end of a notice's time is said once, with its text, after the wall has hidden it; whoever keeps the settings switches it off, and the
    /// change that comes back at once brings nothing back. The close button says nothing: it hides for this run only, and anyone can press it.
    void theEndOfAnAnnouncementIsSaidOnce() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(1));
        QStringList ended;
        bool hiddenThen = false;
        connect(f.widget.get(), &WallWidget::announcementEnded, f.widget.get(), [&](const QString& text) {
            ended << text;
            hiddenThen = !f.widget->banner().visible() && f.widget->layout().banner.isEmpty();
            QVERIFY(f.rig.store.endAnnouncement(text).ok());
        });
        QVERIFY(f.widget->banner().visible());
        QTRY_VERIFY_WITH_TIMEOUT(!ended.isEmpty(), 4000);
        QCOMPARE(ended, QStringList{bannerConfig(1).announcementText});
        QVERIFY(hiddenThen);
        QVERIFY(!f.rig.store.config().features.announcementBanner);
        QVERIFY(!f.widget->banner().visible());
        QVERIFY(!f.widget->marqueeRunning());
        QCOMPARE(f.widget->autoHideDelayMs(), -1);
        // switched on again by a person: shown again, for another whole period
        QVERIFY(f.rig.store.update([](config::Config& c) { c.features.announcementBanner = true; }).ok());
        QVERIFY(f.widget->banner().visible());
        QVERIFY(f.widget->autoHideDelayMs() > 0);
        QTest::mouseClick(f.widget.get(), Qt::LeftButton, Qt::NoModifier, f.widget->layout().bannerClose.center().toPoint());
        QVERIFY(!f.widget->banner().visible());
        QTest::qWait(1200);
        QCOMPARE(ended.size(), 1);
        QVERIFY(f.rig.store.config().features.announcementBanner);
    }

    void hoveringPausesTheMarqueeAndTheAutoHide() {
        Fixture f(baghdadUtc(2027, 3, 15, 10, 0, 0), bannerConfig(30, longAnnouncement()));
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
        settle();
        const qint64 total = qint64(f.widget->width()) * f.widget->height();
        QVERIFY(rec.area() >= total * 9 / 10);
        QVERIFY(f.rig.theme.occasion() == theme::Occasion::Eid);
    }
};

QTEST_MAIN(TestWallWidget)
#include "test_wall_widget.moc"
