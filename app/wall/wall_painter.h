// Paints the wall: a WallState, a WallLayout and a palette in, pixels out. One class used by the widget and by the golden tests, so what
// the tests compare is exactly what the wall draws. All text goes through text::layoutText (policy line boxes, bundled fonts, one font
// family); every text is fitted into its layout box, and with setReportOverflow(true) the painter checks that the ink of every text really
// stays inside the box it was given (the wall's version of the corpus test's "no ink outside the line box").
#pragma once

#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QRect>
#include <QStringList>

#include "theme/tokens.h"
#include "wall/wall_format.h"
#include "wall/wall_layout.h"
#include "wall/wall_state.h"

class QPainter;

namespace mithnah::wall {

/// How far (design px) the five times' paint reaches outside their cells: the next cell's glow (8) and its border's half width, with room.
/// The row is painted wherever this halo meets the clip, and WallWidget repaints the row with the same margin.
constexpr double kRowHaloDesignPx = 16;

/// The announcement banner's frame: what to scroll and where in its cycle.
struct BannerFrame {
    bool visible = false;
    QString text;
    double phase = 0;              ///< 0..1 of one pass
    bool closeHovered = false;
};

class WallPainter {
public:
    /// A logo (any size); empty image: none.
    void setLogo(const QImage& logo);
    bool hasLogo() const { return !logo_.isNull(); }

    /// Collects a description of every text whose ink left its box (tests); off by default.
    void setReportOverflow(bool on) { reportOverflow_ = on; }
    const QStringList& overflows() const { return overflows_; }
    void clearOverflows() { overflows_.clear(); }

    /// Paints what intersects the painter's clip. The static ornaments come from a cached pixmap that is rebuilt when the layout or the
    /// occasion changes.
    /// `textScale` is the operator's setting; the layout may have used less (WallLayout::textScale) and that is what draws.
    void paint(QPainter* p, const WallState& state, const WallLayout& layout, const theme::Palette& palette, double textScale, const BannerFrame& banner);

    /// Drops every cache (the text size or the window size changed).
    void invalidate();

    /// The pixel size the last paint used for a role, the smallest when a role has two lines (-1: not drawn). Recorded for the location line and the warnings only: a test
    /// proves they stay readable (at least 20 px at 1280x720).
    int lastPx(TextRole role) const { return lastPx_.value(static_cast<int>(role), -1); }
    /// The warning lines the last paint drew, in the order it drew them (the masthead's notice row first, then the default-location row, then the time warning), and the
    /// last of them. Recorded for the warnings only: a test proves the row says the sentence it should, not another one, and in its place.
    QStringList warningTexts() const { return warningTexts_; }
    QString lastText(TextRole role) const { return role == TextRole::Warning && !warningTexts_.isEmpty() ? warningTexts_.last() : QString(); }

private:
    struct Run;
    Run shape(const QString& s, TextRole role, int px, const QColor& color) const;
    int fitPx(const QString& s, TextRole role, double boxW, double boxH, double capScale);
    /// Draws one line centred in `box` (width by `align`), fitted to the box; returns the left edge of the drawn text and its width.
    QRectF drawLine(QPainter* p, const QString& s, TextRole role, const QRectF& box, const QColor& color, Qt::Alignment align = Qt::AlignHCenter,
                    double capScale = 1.0);
    void recordPx(TextRole role, int px);
    void note(const QString& what, const QRectF& ink, const QRectF& box);
    double baselineFor(const QRectF& box, TextRole role, int px) const;
    int referenceClockPx(const WallLayout& layout, bool withSuffix, double textScale);

    void ensureBackground(const WallState& state, const WallLayout& layout, const theme::Palette& pal);
    void paintBanner(QPainter* p, const WallLayout& L, const theme::Palette& pal, double textScale, const BannerFrame& banner);
    void paintMasthead(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal);
    void paintDates(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal);
    void paintClockZone(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale);
    void paintEventStrip(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale);
    void paintRow(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale);
    void paintSalawat(QPainter* p, const WallLayout& L, const theme::Palette& pal);
    void paintLogo(QPainter* p, const WallLayout& L);
    /// The mark in front of a masthead line: a warning triangle on a pill, the location pin, or none (the calm line of the last update: nothing is wrong).
    enum class LineMark { Triangle, Caution, Pin, None };   // Caution: the triangle in the warning colour, not the danger colour (ruling 817)
    void warningLine(QPainter* p, const QRectF& box, const QString& text, const QColor& textColor, LineMark mark, const theme::Palette& pal);

    QImage logo_;
    QImage logoScaled_;
    QString logoKey_;
    QPixmap background_;
    QString backgroundKey_;
    QHash<QString, int> fitCache_;
    QHash<int, int> lastPx_;
    QStringList warningTexts_;
    bool reportOverflow_ = false;
    QStringList overflows_;
    QString textKeyScale_;
    double unit_ = 1;
    double scale_ = 1;
};

}  // namespace mithnah::wall
