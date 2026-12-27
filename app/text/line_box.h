// The line-box policy (tests/fixtures/arabic/line-box-policy.json, verified in Phase 0a on Linux and Windows).
//
// Qt's own line box (hhea ascent + descent) is too small for full tashkeel: stacked marks leave it above and below. The policy says how
// much extra room, in em of the font's pixel size, the app must reserve above, below and beside the native line box so that the ink of
// the 73 + 40 test strings stays inside the line. Every line of a text block gets that box and ONE pitch (the box height), so
//   - a page of N lines is N x pitch tall whatever the words are (the paginator counts lines, never measures ink),
//   - no mark of one line can touch the next line,
//   - the same deck and size always give the same geometry (determinism for the page count on wall and phone).
// Numbers are copied from the JSON (the JSON is the evidence; tests/unit/app_shell/test_text.cpp checks the table against it).
#pragma once

#include <QFont>
#include <QRectF>
#include <QString>

namespace mithnah::text {

struct LineBoxPolicy {
    double topEm = 0.7;
    double bottomEm = 0.35;
    double sideEm = 0.05;
};

/// Horizontal ink inset (em), OURS, not part of the spike policy: lines wrap at (block width - 2 * inset) and sit inside the block, so the
/// ink of a full-width line cannot leave the policy box sideways. Why: glyph outlines (stacked marks at the line edge, e.g. U+0672 with a
/// fatha) overhang their advance; the real-pack corpus (tests/visual/text) measures up to 0.125 em over the 21,713 unique lines of the 538
/// visible decks, against a policy side room of 0.05 em (the spike's 113 strings had no such line). Needed: inset >= overhang - side =
/// 0.075 em; 0.10 leaves 0.025 em (3 px at 120 px) of headroom. The corpus test fails when the measured overhang exceeds inset + side.
inline constexpr double kInkInsetEm = 0.10;

/// A paragraph that STARTS with a combining mark (a content defect: the mark belongs to the previous line; 5 unique lines in 5 visible decks
/// at the time of writing, listed by the corpus test) has a mark without a base letter, which Qt places up to 0.183 em beyond the line
/// start. Such a paragraph gets this much extra inset on top of kInkInsetEm so its ink still stays in the policy box. The text is NOT
/// altered (sacred text; whether to move the mark is a content decision).
inline constexpr double kOrphanMarkExtraEm = 0.10;

/// The policy of a bundled family; any other family gets the most generous one (Amiri's), never a smaller box.
LineBoxPolicy lineBoxPolicy(const QString& family);

/// Pixel geometry of one line of `font`. All lines of a block share it.
struct LineGeometry {
    double ascent = 0;       ///< native, above the baseline
    double descent = 0;      ///< native, below the baseline
    double extraTop = 0;     ///< policy room above the native box
    double extraBottom = 0;  ///< policy room below
    double side = 0;         ///< policy room at each side
    double inset = 0;        ///< layout inset at each side (kInkInsetEm): text lives in [inset, width - inset] of its block
    double pitch = 0;        ///< whole pixels: extraTop + ascent + descent + extraBottom, rounded up
    /// The line box of a line of width `width` whose top is at y = 0: [-side, width + side] x [0, pitch].
    QRectF box(double width) const { return QRectF(-side, 0, width + 2 * side, pitch); }
    /// Distance from the line box top to the baseline.
    double baseline() const { return extraTop + ascent; }
};

/// `snug` leaves out the room for full tashkeel above and below the native box: only for a sentence of the app's own words, which carry none.
LineGeometry lineGeometry(const QFont& font, bool snug = false);

}  // namespace mithnah::text
