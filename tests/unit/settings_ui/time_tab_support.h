// What the time tab's tests share (test_settings_ui, test_settings_fit, test_settings_ink, test_settings_inkone, test_settings_inkbox): the hand-made time port, the readings of the fit
// cells, the report a failed cell prints, the ink and scroll-mark checks, and a timer that prints where the time of the heavy tests goes.
#pragma once

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QImage>
#include <QMap>
#include <QPixmap>
#include <QRect>
#include <QSize>
#include <QString>
#include <QTest>
#include <QVector>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <utility>

#include "fonts/font_set.h"
#include "settings/settings_overlay.h"
#include "settings/time_port.h"
#include "time/time_source.h"

using namespace mithnah;
using namespace mithnah::settings;

namespace {

/// The question's states by hand: the real source does not give ZoneChanged and wallBeforeChange yet (core/time/README.md, "Not there yet").
class FakePort : public TimePort {
public:
    time::TimeReading read() override {
        ++reads;
        return reading;
    }
    common::Status acknowledgeClock() override {
        ++acks;
        if (result.ok() && afterAnswer) reading = *afterAnswer;
        return result;
    }
    common::Status useWindowsTime() override {
        ++windows;
        if (result.ok() && afterAnswer) reading = *afterAnswer;
        return result;
    }
    time::WallEntryAnswer beginWallEntry(const common::CivilDateTime& wall) override {
        ++begins;
        time::WallEntryAnswer a;
        a.refusal = refusal;
        held.reset();
        if (!a.ok()) return a;
        a.entry = entryLike;
        a.entry.id = ++lastId;
        a.entry.wall = wall;
        held.emplace(a.entry);
        return a;
    }
    std::optional<time::WallEntry> wallEntry() override { return held; }
    common::Status setTimeAtWall(std::uint64_t id) override {
        if (!held || held->id != id) return common::Status::failure("time.no_pending_proposal", "no such entry");
        if (!result.ok()) return result;
        saved.push_back(held->wall);
        held.reset();
        if (afterAnswer) reading = *afterAnswer;
        return result;
    }
    void cancelWallEntry() override { held.reset(); }
    time::WallRefusal refusal = time::WallRefusal::None;
    time::WallEntry entryLike;                      ///< the warnings of the next entry
    std::optional<time::WallEntry> held;
    QVector<common::CivilDateTime> saved;
    std::uint64_t lastId = 0;
    int begins = 0;
    time::TimeReading reading;
    std::optional<time::TimeReading> afterAnswer;   ///< what the next reading says once an answer was accepted
    common::Status result;
    int reads = 0, acks = 0, windows = 0;
};

inline common::CivilDateTime wallAt(int hour, int minute) { return common::CivilDateTime{{2025, 10, 9}, hour, minute, 0}; }
/// An optional time that is there or not, built by two returns instead of a conditional expression: GCC 8's -Wmaybe-uninitialized takes a conditional that makes
/// a std::optional of a plain struct for a use of an uninitialised value (a false alarm, and -Werror).
inline std::optional<common::CivilDateTime> wallIf(bool present, int hour, int minute) {
    if (present) return wallAt(hour, minute);
    return std::nullopt;
}

inline time::TimeReading readingOf(const common::CivilDateTime& wall, unsigned warnings, time::TimeQuestion q,
                                   std::optional<common::CivilDateTime> windowsWall = std::nullopt,
                                   std::optional<common::CivilDateTime> before = std::nullopt) {
    time::TimeReading r;
    r.wall = wall;
    r.warnings = warnings;
    r.question = q;
    r.windowsWall = windowsWall;
    r.wallBeforeChange = before;
    return r;
}

enum class FitVariant { Plain, ZoneWarning, ZoneChangedWithBefore };

inline QString fitWhere(FitVariant v, bool twoTimes, QSize size, const char* textSize) {
    const char* names[] = {"plain", "zone warning on top", "zone change with the time before"};
    return QStringLiteral("%1 time%2, %3, %4x%5, text %6")
        .arg(twoTimes ? QStringLiteral("two") : QStringLiteral("one"), twoTimes ? QStringLiteral("s") : QString(), QString::fromLatin1(names[static_cast<int>(v)]))
        .arg(size.width()).arg(size.height()).arg(QString::fromLatin1(textSize));
}

constexpr unsigned kDoubtBits = time::kTimeWarningBeforeLastSeen | time::kTimeWarningCorrectionUnconfirmed;

inline const Row* rowNamed(const QVector<Row>& rows, const char* id) {
    for (const Row& r : rows)
        if (r.id == QLatin1String(id)) return &r;
    return nullptr;
}

/// The reading each fit cell shows. `sameDay` only matters with two times: otherwise Windows' time is on the next day.
inline time::TimeReading fitReading(FitVariant v, bool twoTimes, bool sameDay) {
    unsigned bits = kDoubtBits;
    if (v == FitVariant::ZoneWarning) bits |= time::kTimeWarningOsOffsetDisagrees;
    const time::TimeQuestion q = v == FitVariant::ZoneChangedWithBefore ? time::TimeQuestion::ZoneChanged : time::TimeQuestion::Confirm;
    time::TimeReading r = readingOf(wallAt(12, 0), bits, q);
    if (twoTimes) {
        if (sameDay) {
            r.windowsWall.emplace(wallAt(12, 40));
        } else {
            r.wall = wallAt(23, 50);
            r.windowsWall.emplace(common::CivilDateTime{{2025, 10, 10}, 0, 30, 0});
        }
    }
    if (v == FitVariant::ZoneChangedWithBefore) r.wallBeforeChange.emplace(wallAt(9, 0));
    return r;
}

/// The rows of a fit test: one row per cell (window size, text size, variant), so that a red cell does not hide the others and one ci run prints every number
/// the director needs (review R3). `twoTimes` adds the one-day / two-day form of the two-times screen.
inline void fitData(bool twoTimes) {
    QTest::addColumn<int>("variantIndex");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QByteArray>("textSizeName");
    QTest::addColumn<bool>("sameDay");
    for (int v = 0; v < 3; ++v)
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const bool sameDay : {true, false}) {
                if (!twoTimes && !sameDay) continue;
                if (!sameDay && v != 0) continue;   // the two-day form has no date line to add: one of each is enough
                for (const char* text : {"normal", "large", "x-large"}) {
                    const QString name = fitWhere(static_cast<FitVariant>(v), twoTimes, size, text) + (twoTimes ? (sameDay ? QStringLiteral(", one day") : QStringLiteral(", two days")) : QString());
                    QTest::newRow(qPrintable(name)) << v << size << QByteArray(text) << sameDay;
                }
            }
}

/// How many of the fully opaque pixels of `alone` have another colour in `grabbed` (more than 60 in a channel), or -1 when the sizes differ.
inline int wrongInkPixels(const QImage& alone, const QImage& grabbed) {
    if (alone.size() != grabbed.size()) return -1;
    int wrong = 0;
    for (int y = 0; y < alone.height(); ++y) {
        const QRgb* a = reinterpret_cast<const QRgb*>(alone.constScanLine(y));
        const QRgb* b = reinterpret_cast<const QRgb*>(grabbed.constScanLine(y));
        for (int x = 0; x < alone.width(); ++x)
            if (qAlpha(a[x]) == 255 && (std::abs(qRed(a[x]) - qRed(b[x])) > 60 || std::abs(qGreen(a[x]) - qGreen(b[x])) > 60 || std::abs(qBlue(a[x]) - qBlue(b[x])) > 60)) ++wrong;
    }
    return wrong;
}

/// What a wrong grab was like. ci run 51017366373 found every pixel of one time wrong, once, and its message could not tell a blank row from a recoloured, moved or
/// covered one. The verdict stays with inkProblem: nothing here makes a red cell pass. With MITHNAH_INK_EVIDENCE=<folder> the pictures are written there as well.
inline QString wrongGrabReport(SettingsOverlay* s, const QString& id, const QRect& row, const QImage& alone, const QImage& grabbed) {
    const auto name = [](QRgb c) { return QColor(c).name(); };
    QMap<QRgb, int> colours;
    QString samples;
    int opaque = 0, sampled = 0, sameAsTime = 0;
    QRgb timeColour = 0;
    for (int y = 0; y < alone.height(); ++y)
        for (int x = 0; x < alone.width(); ++x) {
            ++colours[grabbed.pixel(x, y) | 0xFF000000u];
            if (qAlpha(alone.pixel(x, y)) != 255) continue;
            timeColour = alone.pixel(x, y);
            if (opaque++ % 100 == 0 && sampled++ < 4) samples += QStringLiteral(" %1,%2 %3 -> %4;").arg(x).arg(y).arg(name(timeColour), name(grabbed.pixel(x, y)));
        }
    for (auto it = colours.cbegin(); it != colours.cend(); ++it)
        if (std::abs(qRed(it.key()) - qRed(timeColour)) <= 60 && std::abs(qGreen(it.key()) - qGreen(timeColour)) <= 60 && std::abs(qBlue(it.key()) - qBlue(timeColour)) <= 60)
            sameAsTime += it.value();
    QString common;
    for (int i = 0; i < 4 && !colours.isEmpty(); ++i) {
        const auto top = std::max_element(colours.begin(), colours.end());
        common += QStringLiteral(" %1 x%2").arg(name(top.key())).arg(top.value());
        colours.erase(top);
    }
    const QImage again = s->grab(row).toImage().convertToFormat(QImage::Format_ARGB32);
    const QImage whole = s->grab().toImage().convertToFormat(QImage::Format_ARGB32);
    const SettingsOverlay::ClockReport now = s->clockReport(id);
    const QRect clip = s->listClip(), view = s->rowsViewport();
    const QString folder = qEnvironmentVariable("MITHNAH_INK_EVIDENCE");
    if (!folder.isEmpty()) {
        const QString base = QStringLiteral("%1/%2-%3-").arg(folder, id).arg(QCoreApplication::applicationPid());
        grabbed.save(base + QStringLiteral("first-grab.png"));
        again.save(base + QStringLiteral("second-grab.png"));
        whole.save(base + QStringLiteral("whole-tab.png"));
        alone.save(base + QStringLiteral("time-alone.png"));
    }
    return QStringLiteral(" [the grab: device pixel ratio %1; most common colours%2; pixels of the time's colour anywhere in the row %3; expected -> found%4 grabbed again: %5 wrong; cut "
                          "from the whole tab: %6 wrong; the time drawn alone again: %7 wrong; row now %8-%9, clip %10-%11, view %12-%13]")
        .arg(grabbed.devicePixelRatio()).arg(common).arg(sameAsTime).arg(samples).arg(wrongInkPixels(alone, again)).arg(wrongInkPixels(alone, whole.copy(row)))
        .arg(wrongInkPixels(alone, now.timeAlone.convertToFormat(QImage::Format_ARGB32))).arg(now.row.top()).arg(now.row.bottom()).arg(clip.top()).arg(clip.bottom()).arg(view.top()).arg(view.bottom());
}

/// Ruling 749. (The rows and each clock row are read in one pass, rowReports() and clockReport(): the single-row accessors lay the whole tab out again at every call.) Every line of every Clock row (the caption, the date, the time), drawn alone by the painter's own helper, leaves ink only inside the box the row gives
/// it: nothing of the time (the tails of «م» and «ص») lies under the next row, and no line's ink meets the ink of the line under it. And the same pixels are in the
/// tab as it is painted: every fully opaque pixel of the time drawn alone has the colour of the time at the same place in the grab (a button or a date painted over it,
/// or a painter that draws it elsewhere than the helper does, turns that red). Every fully opaque pixel is compared, the tail of «م» being only 3 or 4
/// pixels wide, with room for an edge a Windows text engine may colour a little (60 per channel; a button over the digits differs by 100 or more in each), only the row's own region is grabbed and scanned (the fit
/// cells call this several times), and the tab fails when more than 1 % of them are wrong in all, or more than half of them are wrong in any one pixel row (a few
/// covered rows of a tail are not a pass). Empty when all of that holds.
inline QString inkProblem(SettingsOverlay* s) {
    QString out;
    const QRect view = s->rowsViewport();
    for (const SettingsOverlay::RowReport& r : s->rowReports()) {
        if (r.kind != RowKind::Clock) continue;
        const SettingsOverlay::ClockReport clock = s->clockReport(r.id);
        const QRect row = clock.row;
        QRect previousInk, previousBox;
        QString previousName;
        const std::pair<ClockPart, QString> parts[] = {{ClockPart::Caption, QStringLiteral("caption")}, {ClockPart::Date, QStringLiteral("date")}, {ClockPart::Time, QStringLiteral("time")}};
        for (const auto& named : parts) {
            const ClockPart part = named.first;
            const QString name = named.second;
            const QRect box = clock.box[static_cast<int>(part)], ink = clock.ink[static_cast<int>(part)];
            if (box.isNull()) continue;   // that line is not there (no caption, no date)
            const QString what = QStringLiteral("%1 of %2: row %3-%4, box %5-%6, ink %7-%8 x %9-%10").arg(name, r.id).arg(row.top()).arg(row.bottom()).arg(box.top()).arg(box.bottom())
                                     .arg(ink.top()).arg(ink.bottom()).arg(ink.left()).arg(ink.right());
            if (ink.isNull()) { out += QStringLiteral(" -- no ink: ") + what; continue; }
            if (part != ClockPart::Caption) {   // (the caption is drawn in a policy line box, as every other text of the tab)
                if (ink.top() < box.top()) out += QStringLiteral(" -- reaches up out of its box: ") + what;
                if (ink.bottom() > box.bottom()) out += QStringLiteral(" -- hangs out of its box at the bottom: ") + what;
            }
            if (ink.bottom() > row.bottom()) out += QStringLiteral(" -- hangs out of its row (under the next row): ") + what;
            if (ink.left() < row.left() || ink.right() > row.right()) out += QStringLiteral(" -- leaves its row at the side: ") + what;
            // the date and the time of one clock share a line: there their boxes, and so their ink, stand apart sideways; lines under one another, apart downwards
            const bool beside = !previousBox.isNull() && box.top() <= previousBox.bottom() && previousBox.top() <= box.bottom();
            if (beside ? box.intersects(previousBox) || ink.intersects(previousInk) : !previousInk.isNull() && ink.top() <= previousInk.bottom())
                out += QStringLiteral(" -- its ink meets the ink of the %1 above it (%2-%3): ").arg(previousName).arg(previousInk.top()).arg(previousInk.bottom()) + what;
            previousInk = ink;
            previousBox = box;
            previousName = name;
            if (part == ClockPart::Time && view.contains(row)) {
                const QImage alone = clock.timeAlone.convertToFormat(QImage::Format_ARGB32);
                const QImage grabbed = s->grab(row).toImage().convertToFormat(QImage::Format_ARGB32);
                if (alone.size() != grabbed.size()) { out += QStringLiteral(" -- the grab and the image of the time are not the same size: ") + what; continue; }
                int opaque = 0, wrong = 0, worstRow = -1;
                double worstShare = 0;
                for (int y = 0; y < alone.height(); ++y) {
                    const QRgb* a = reinterpret_cast<const QRgb*>(alone.constScanLine(y));
                    const QRgb* b = reinterpret_cast<const QRgb*>(grabbed.constScanLine(y));
                    int rowOpaque = 0, rowWrong = 0;
                    for (int x = 0; x < alone.width(); ++x) {
                        if (qAlpha(a[x]) != 255) continue;
                        ++rowOpaque;
                        if (std::abs(qRed(a[x]) - qRed(b[x])) > 60 || std::abs(qGreen(a[x]) - qGreen(b[x])) > 60 || std::abs(qBlue(a[x]) - qBlue(b[x])) > 60) ++rowWrong;
                    }
                    opaque += rowOpaque;
                    wrong += rowWrong;
                    if (rowOpaque > 0 && double(rowWrong) / rowOpaque > worstShare) { worstShare = double(rowWrong) / rowOpaque; worstRow = y; }
                }
                if (opaque == 0) out += QStringLiteral(" -- no opaque pixel to compare: ") + what;
                else if (wrong * 100 > opaque) out += QStringLiteral(" -- %1 of %2 opaque pixels of the time are not what the tab shows there (covered or drawn elsewhere): ").arg(wrong).arg(opaque) + what + wrongGrabReport(s, r.id, row, alone, grabbed);
                else if (worstShare > 0.5) out += QStringLiteral(" -- more than half of the opaque pixels of pixel row %1 of the row are not what the tab shows there (a tail covered): ").arg(worstRow) + what;
            }
        }
    }
    return out;
}

/// The fonts the tests of the time tab measure and draw with (every test class that has them calls this from initTestCase(), as test_settings_ui does).
inline bool loadTestFonts() { return fonts::loadUiFont().ok() && fonts::loadReadingFont().ok(); }

/// Ruling 691: whenever anything lies below the view the screen says so (the scroll mark at the edge). Empty when that holds; under a zone warning, where the
/// zone step is first below the view (706 c), the mark is what tells the operator that more is there.
inline QString markProblem(SettingsOverlay* s) {
    const QRect view = s->rowsViewport();
    bool below = false;
    for (const SettingsOverlay::RowReport& r : s->rowReports())
        if (!view.contains(r.rect)) below = true;
    if (below && !s->moreLiesBelow()) return QStringLiteral("something lies below the view but the scroll mark is not shown");
    return QString();
}

/// What a failed fit assertion prints: which of ruling 706's (a) (b) (c) were applied, the viewport, and every row of the tab with its top and bottom in the
/// viewport's own coordinates (the scroll as it is), so that ci's log carries the real numbers to the director.
inline QString fitReport(SettingsOverlay* s, const QString& where) {
    const int level = s->fitLevel();
    const QRect view = s->rowsViewport();
    QString out = where + QStringLiteral(" | applied: ") + (level == 0 ? QStringLiteral("none of (a)(b)(c)(c2)") : level == 1 ? QStringLiteral("(a)") : level == 2 ? QStringLiteral("(a)(b)") : level == 3 ? QStringLiteral("(a)(b)(c)") : QStringLiteral("(a)(b)(c)(c2)")) +
                  QStringLiteral(" | font px: 28 -> %1, 32 -> %2, 58 -> %3 | viewport height %4, scroll %5 | rows (id top-bottom, lines):")
                      .arg(s->fontPixels(28)).arg(s->fontPixels(32)).arg(s->fontPixels(58)).arg(view.height()).arg(s->scrollOffset());
    out += QStringLiteral(" | ink boxes (749): time %1 px compact / %2 px large, date %3 px; policy line pitch of the compact time %4 px |").arg(s->clockTimeBoxHeight(true)).arg(s->clockTimeBoxHeight(false))
               .arg(s->clockDateBoxHeight()).arg(s->clockDigitsHeight(true));
    for (const SettingsOverlay::RowReport& r : s->rowReports()) {
        const QRect g = r.rect;
        out += QStringLiteral(" %1 %2-%3 x%4").arg(r.id).arg(g.top() - view.top()).arg(g.bottom() - view.top()).arg(r.lines);
        if (r.kind == RowKind::Clock) {
            const SettingsOverlay::ClockReport clock = s->clockReport(r.id);
            const QRect box = clock.box[static_cast<int>(ClockPart::Time)], ink = clock.ink[static_cast<int>(ClockPart::Time)];
            const QRect dbox = clock.box[static_cast<int>(ClockPart::Date)], dink = clock.ink[static_cast<int>(ClockPart::Date)];
            out += QStringLiteral(" [time box %1-%2, ink %3-%4").arg(box.top() - view.top()).arg(box.bottom() - view.top()).arg(ink.top() - view.top()).arg(ink.bottom() - view.top());
            if (!dbox.isNull()) out += QStringLiteral("; date box %1-%2, ink %3-%4").arg(dbox.top() - view.top()).arg(dbox.bottom() - view.top()).arg(dink.top() - view.top()).arg(dink.bottom() - view.top());
            out += QLatin1Char(']');
        }
        out += QLatin1Char(';');
    }
    return out;
}

/// The time each heavy test function takes ("TIMING" lines: one per cell as it ends, so that a run stopped by its time limit still shows where it was, and a summary per
/// test function at the end; they are in the log file of every job and in the windows job's ctest -V). A test class calls begin() from init(), end() from cleanup()
/// and print() from cleanupTestCase().
class HeavyTiming {
public:
    void begin() { timer_.start(); }
    void end() {
        const qint64 ms = timer_.elapsed();
        Entry& e = byFunction_[QString::fromLatin1(QTest::currentTestFunction())];
        ++e.cells;
        e.totalMs += ms;
        runMs_ += ms;
        // one line per cell as it ends: a run that is stopped by its time limit never reaches print(), and these lines are what it leaves behind
        qInfo().noquote() << QStringLiteral("TIMING cell %1 [%2]: %3 ms (this function %4 ms, this run %5 ms)").arg(QString::fromLatin1(QTest::currentTestFunction()), QString::fromLatin1(QTest::currentDataTag() ? QTest::currentDataTag() : "")).arg(ms).arg(e.totalMs).arg(runMs_);
        if (ms >= e.slowestMs) {
            e.slowestMs = ms;
            e.slowest = QString::fromLatin1(QTest::currentDataTag() ? QTest::currentDataTag() : "");
        }
    }
    void print() const {
        qint64 all = 0;
        for (auto it = byFunction_.constBegin(); it != byFunction_.constEnd(); ++it) {
            all += it.value().totalMs;
            qInfo().noquote() << QStringLiteral("TIMING %1: %2 cells, %3 ms in all, slowest %4 ms (%5)").arg(it.key()).arg(it.value().cells).arg(it.value().totalMs).arg(it.value().slowestMs).arg(it.value().slowest);
        }
        qInfo().noquote() << QStringLiteral("TIMING all heavy cells of this run: %1 ms").arg(all);
    }

private:
    struct Entry {
        int cells = 0;
        qint64 totalMs = 0;
        qint64 slowestMs = -1;
        QString slowest;
    };
    QElapsedTimer timer_;
    qint64 runMs_ = 0;
    QMap<QString, Entry> byFunction_;
};

}  // namespace
