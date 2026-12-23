// Paints the wall: a WallState, a WallLayout and a palette in, pixels out. One class used by the widget and by the golden tests, so what
// the tests compare is exactly what the wall draws. All text goes through text::layoutText (policy line boxes, bundled fonts, one font
// family); every text is fitted into its layout box, and with setReportOverflow(true) the painter checks that the ink of every text really
// stays inside the box it was given (the wall's version of the corpus test's "no ink outside the line box").
#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QPair>
#include <QPixmap>
#include <QRect>
#include <QStringList>
#include <QVector>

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
    /// With the overflow report on: every text the last paint drew and its ink, in the layout's coordinates (the clock zone's texts before its drift).
    const QVector<QPair<QString, QRectF>>& inks() const { return inks_; }

    /// The clock's colon (M-G2 B14, the owner's question Q5): `Plain`, three runs with 0.12 em clear at each side of the colon; `SpacedDim`, the same with the
    /// colon in accentText at about 70 %. Plain is the default until the owner picks; no golden uses the other.
    enum class ClockColon { Plain, SpacedDim };
    void setClockColonStyle(ClockColon style) { colon_ = style; }

    /// Whether a phone is paired: without one the "clock is not set" row does not send anybody to a phone. True until told, the sentence of 1.0.5.
    void setPhonePaired(bool paired) { phonePaired_ = paired; }
    bool phonePaired() const { return phonePaired_; }

    /// Paints what intersects the painter's clip. The static ornaments come from a cached pixmap that is rebuilt when the layout or the
    /// occasion changes.
    /// `textScale` is the operator's setting; the layout may have used less (WallLayout::textScale) and that is what draws.
    void paint(QPainter* p, const WallState& state, const WallLayout& layout, const theme::Palette& palette, double textScale, const BannerFrame& banner);

    /// Where the clock's digits and suffix can be (at any minute), and the pill of the one large line as `state` has it, in the layout's coordinates before
    /// the drift: what the widget repaints for a minute, instead of the whole zone. Empty where the layout has none.
    QRectF clockArea(const WallState& state, const WallLayout& layout, double textScale);
    QRectF nextLineArea(const WallState& state, const WallLayout& layout, double textScale);

    /// Whether the announcement `text` fits its banner: it then stands still, centred, and nothing has to scroll (W-8).
    bool bannerFits(const QString& text, const WallLayout& layout);

    /// Drops every cache (the text size or the window size changed).
    void invalidate();

    /// The pixel size the last paint used for a role, the smallest when a role has several lines (-1: not drawn). Recorded for every role: a test proves the
    /// location line and the warnings stay readable (at least 20 px at 1280x720).
    int lastPx(TextRole role) const;
    /// Every pixel size the last paint drew a role at, in drawing order (the five cells: five entries; the suffix of a time is not one of them).
    QList<int> drawnPx(TextRole role) const { return pxDrawn_.value(static_cast<int>(role)); }
    /// The ink of the clock's three runs the last paint drew (hours, colon, minutes, left to right), or nothing if the clock was drawn as one run (no colon).
    const QVector<QRectF>& clockRuns() const { return clockRuns_; }
    /// The ink of the clock's suffix the last paint drew (empty: none), and the arch of the plan it was painted with (empty: none) with its rise.
    QRectF suffixInk() const { return suffixInk_; }
    QRectF archBox() const { return clockPlan_.arch; }
    double archRise() const { return clockPlan_.rise; }
    /// The warning lines the last paint drew, in the order it drew them (the time row first, then the masthead's shared notice row, then the default-location row;
    /// row 24, ruling 834), and the last of them. Recorded for the warnings only: a test proves the row says the sentence it should, not another one, and in its place.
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
    /// Takes the sizes from `layout` (unit, scales) for what follows; paint() and the two area functions start with it.
    void useLayout(const WallLayout& layout);
    /// The width of the clock's group at `px` with every digit the widest one, so it does not change with the minute.
    /// The box the announcement's text stands or runs in, and its size.
    QRectF bannerTextBox(const WallLayout& L) const;
    int bannerPx(const WallLayout& L) const;
    double clockGroupWidth(int px, bool withSuffix) const;
    /// The clock and the arch around it, one plan for every minute: the arch goes round the widest time with room for the drift, and the digits are as large
    /// as fits under it. No arch where the wall is so crowded that the digits would come near the five times' size: the digits take the room.
    struct ClockPlan {
        int px = 0;
        double baseline = 0;
        QRectF arch;       ///< empty: none
        double rise = 0;
    };
    ClockPlan clockPlan(const WallLayout& layout, bool withSuffix, double textScale);
    /// The one size of the five times (M-G2 D3): the largest px at which «٠٠:٠٠» in the widest digit (and the wider of ص / م at 0.6 of it, with the 12 h
    /// clock) fits `box`, capped by the size the layout gave the times.
    int referenceCellPx(const QRectF& box, bool withSuffix);
    /// The Arabic-Indic digit with the widest advance in the wall's font (the reference fits use it, so a size does not change with the minute).
    QChar widestDigit() const;
    /// The design size of a role in the layout being painted (the secondary scale s or the times' r, and the soft floors as the layout lowered them).
    double designOf(TextRole role) const;

    void ensureBackground(const WallState& state, const WallLayout& layout, const theme::Palette& pal, double textScale);
    void paintBanner(QPainter* p, const WallLayout& L, const theme::Palette& pal, double textScale, const BannerFrame& banner);
    void paintMasthead(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal);
    void paintDates(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal);
    void paintClockZone(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale);
    /// The one large line in its pill: the next time's name and how long, or that the time is not confirmed.
    /// Its size and its pill, for the painting and for nextLineArea(). The pill is never narrower than the arch that stands on it.
    QRectF nextLinePill(const WallState& s, const WallLayout& L, double textScale, int* px);
    void paintNextLine(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale);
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
    QString clockPlanKey_;
    ClockPlan clockPlan_;
    QHash<int, QList<int>> pxDrawn_;
    QVector<QRectF> clockRuns_;
    QRectF suffixInk_;
    QStringList warningTexts_;
    bool reportOverflow_ = false;
    QStringList overflows_;
    QVector<QPair<QString, QRectF>> inks_;
    QString textKeyScale_;
    double unit_ = 1;
    double scale_ = 1;                     ///< the layout's secondary scale s
    const WallLayout* layout_ = nullptr;   ///< the layout being painted (only during paint())
    ClockColon colon_ = ClockColon::Plain;
    bool phonePaired_ = true;
};

}  // namespace mithnah::wall
