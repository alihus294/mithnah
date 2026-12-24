// Paints the approved wall (ruling 887): a WallState and a WallLayout in, pixels out. One class used by the widget and by the golden tests, so what the
// tests compare is exactly what the wall draws. The plate of the look lies under everything; on it there is text and nothing behind the text. All text
// goes through text::layoutText (the bundled font, its own bold file); a text that does not fit its Slot is drawn smaller, never outside it, and with
// setReportOverflow(true) the painter checks that the ink of every text really stays inside the box it was given.
#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QPair>
#include <QPixmap>
#include <QStringList>
#include <QVector>

#include "wall/wall_layout.h"
#include "wall/wall_looks.h"
#include "wall/wall_state.h"
#include "wall/wall_turns.h"

class QPainter;

namespace mithnah::wall {

/// The announcement as the wall shows it now.
struct BannerFrame {
    bool visible = false;
    QString text;
    int page = 0;                  ///< of a text longer than two lines
    bool closeHovered = false;
};

/// An announcement cut into the lines the wall draws, once and for all: nothing moves.
struct AnnouncementLines {
    QStringList lines;
    int px = 0;
    int maxLines = 2;              ///< of one page: 2, or 1 beside several notices
    int perPage() const { return maxLines; }
    int pages() const { return (lines.size() + maxLines - 1) / maxLines; }
};

/// The bottom line of a state (wall_turns.h bottomLineFor); the widget needs it too, for the close mark's clicks.
BottomLine bottomLineOf(const WallState& state, bool announcement);

class WallPainter {
public:
    /// A logo (any size); empty image: none.
    void setLogo(const QImage& logo);

    /// Paints on the look's one ground colour instead of its plate (the goldens' pictures; never set by the widget).
    void setFlatPlate(bool on) { flatPlate_ = on; }

    /// Collects a description of every text whose ink left its box (tests); off by default.
    void setReportOverflow(bool on) { reportOverflow_ = on; }
    const QStringList& overflows() const { return overflows_; }
    void clearOverflows() { overflows_.clear(); }
    /// With the overflow report on: every text the last paint drew and its ink (the clock before its drift).
    const QVector<QPair<QString, QRectF>>& inks() const { return inks_; }

    /// Paints what intersects the painter's clip. The scaled plate is cached until the look or the window's size changes.
    void paint(QPainter* p, const WallState& state, const WallLayout& layout, const BannerFrame& banner);

    /// Drops every cache (the text size or the window size changed).
    void invalidate();

    /// `text` in lines `width` wide: one line at `linePx` if it fits, else lines at the two-line size.
    AnnouncementLines announcement(const QString& text, double width, double linePx, int maxLines);
    /// The layout of a wall with this input and announcement: the one place that decides how many lines the announcement takes.
    WallLayout layoutFor(LayoutInput in, const QString& announcement);

    /// The smallest pixel size the last paint used for a role (-1: not drawn), and every one, in drawing order.
    int lastPx(TextRole role) const;
    QList<int> drawnPx(TextRole role) const { return pxDrawn_.value(static_cast<int>(role)); }
    /// The ink of the clock's three runs the last paint drew (hours, colon, minutes, left to right), or nothing if it had no colon to raise.
    const QVector<QRectF>& clockRuns() const { return clockRuns_; }
    /// The notices the last paint drew, from the top.
    QStringList warningTexts() const { return warningTexts_; }
    /// What the last paint drew on the bottom line (every line of an announcement's page).
    QStringList bottomTexts() const { return bottomTexts_; }

private:
    struct Run;
    Run shape(const QString& s, bool bold, int px, const QColor& color) const;
    /// The largest size up to the slot's own at which the line's ink stays inside the slot.
    int fitPx(const QString& s, bool bold, const Slot& slot);
    /// One line on the slot's baseline: at its right edge or in its middle.
    void drawLine(QPainter* p, const QString& s, bool bold, const Slot& slot, int px, const QColor& color, TextRole role, bool centred);
    /// A time in bold with its colon raised, in the middle of the slot; the ink of its runs, left to right.
    QVector<QRectF> drawTime(QPainter* p, const QString& s, const Slot& slot, int px, const QColor& color, TextRole role);
    /// The largest size at which the widest "٣٣:٣٣" fits `width`: a time's size does not change with the minute.
    int timePx(double width, double nominal);
    void note(const QString& what, const QRectF& ink, const QRectF& box);

    void paintName(QPainter* p, const WallState& s, const WallLayout& L, const QColor& ink);
    void paintPrayers(QPainter* p, const WallState& s, const WallLayout& L, const WallPalette& pal);
    void paintNotice(QPainter* p, const Slot& slot, const QString& text, bool triangle, const WallPalette& pal);
    void paintNotices(QPainter* p, const WallState& s, const WallLayout& L, const WallPalette& pal);
    void paintBottom(QPainter* p, const WallState& s, const WallLayout& L, const WallPalette& pal, const BannerFrame& banner);
    void paintLogo(QPainter* p, const WallLayout& L);

    QImage logo_;
    QImage logoScaled_;
    QPixmap plate_;
    Look plateLook_ = Look::Day;
    bool flatPlate_ = false;
    QHash<QString, int> fitCache_;
    QString announcementKey_;
    AnnouncementLines announcement_;
    double timeWidth_ = 0;   ///< of the reference time, per pixel of size
    QHash<int, QList<int>> pxDrawn_;
    QVector<QRectF> clockRuns_;
    QStringList warningTexts_;
    QStringList bottomTexts_;
    bool reportOverflow_ = false;
    QStringList overflows_;
    QVector<QPair<QString, QRectF>> inks_;
};

}  // namespace mithnah::wall
