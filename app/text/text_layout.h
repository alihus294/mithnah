// The text renderer: Qt's own QTextLayout (path A, Phase 0 decision 1) with ONE line pitch for the whole block.
//
//   LaidText t = layoutText(deckLines, readingStyle(96), 1700);
//   t.height()            == t.lineCount() * t.geometry().pitch          (a pure function of font, size and line count)
//   t.paint(&painter, QPointF(x, y));
//
// - Paragraphs are separated by '\n' in the input (empty paragraphs are skipped). A paragraph wraps at word boundaries (anywhere when a
//   word is wider than the block), in the style's base direction; lines are aligned inside the block width.
// - Every line gets a policy line box (text/line_box.h): native ascent+descent plus the tashkeel room, pitch rounded up to whole pixels.
//   Line i occupies [i * pitch, (i + 1) * pitch). The baseline is at i * pitch + geometry().baseline().
// - Nothing here measures ink to decide layout; inkBounds() exists to PROVE that the ink of every line stays inside its box.
//   Glyph-level bounds from the font (QRawFont::boundingRect of every glyph at its shaped position), cross-checked against a raster scan
//   in tests/unit/app_shell/test_text.cpp.
// - stats() reports glyph count, glyphs that are the font's .notdef (index 0, "missing glyph") and the families really used. A run in a
//   family that is not one of the two bundled ones means Qt reached for a system font.
#pragma once

#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QTextLayout>

#include <memory>
#include <utility>
#include <vector>

#include "text/line_box.h"
#include "text/text_style.h"

class QPainter;

namespace mithnah::text {

struct GlyphStats {
    int glyphs = 0;
    int missing = 0;           ///< glyph index 0 (.notdef) in any run
    QSet<QString> families;    ///< raw font family of every run
    void merge(const GlyphStats& other) {
        glyphs += other.glyphs;
        missing += other.missing;
        families.unite(other.families);
    }
};

class LaidText {
public:
    LaidText();
    ~LaidText();
    LaidText(LaidText&&) noexcept;
    LaidText& operator=(LaidText&&) noexcept;
    LaidText(const LaidText&) = delete;
    LaidText& operator=(const LaidText&) = delete;

    int lineCount() const { return static_cast<int>(lines_.size()); }
    bool truncated() const { return truncated_; }
    const LineGeometry& geometry() const { return geometry_; }
    double width() const { return width_; }
    double height() const { return lineCount() * geometry_.pitch; }
    const TextStyle& style() const { return style_; }

    /// Policy box of line i in block coordinates (top-left of the block = (0, 0)).
    QRectF lineBox(int line) const;
    /// Union of the glyph outline boxes of line i in block coordinates; an empty rect for a line without ink.
    QRectF inkBounds(int line) const;
    /// Horizontal inset of the line's paragraph: geometry().inset, plus kOrphanMarkExtraEm when the paragraph starts with a combining mark.
    double lineInset(int line) const;
    /// Width of the line's shaped text.
    double lineWidth(int line) const;
    QString lineText(int line) const;
    /// Where character `index` of lineText(line) stands on the line: {left, right} in block coordinates, from the layout's own cursor
    /// positions (QTextLine::cursorToX), so it follows the bidi order the layout really made. Tests use it to read the visual order of
    /// digit groups; nothing on the wall depends on it.
    std::pair<double, double> charSpan(int line, int index) const;
    GlyphStats stats(int line) const;
    GlyphStats stats() const;

    void paint(QPainter* painter, const QPointF& topLeft) const;
    /// Only line i (tests scan one line's ink on an empty canvas).
    void paintLine(QPainter* painter, const QPointF& topLeft, int line) const;

private:
    friend LaidText layoutText(const QStringList&, const TextStyle&, double, int);
    struct Para {
        std::unique_ptr<QTextLayout> layout;
        double inset = 0;
    };
    struct LineRef {
        int para = 0;
        int index = 0;
    };
    QTextLine textLine(int line) const;

    TextStyle style_;
    LineGeometry geometry_;
    double width_ = 0;
    bool truncated_ = false;
    std::vector<Para> paras_;
    std::vector<LineRef> lines_;
};

/// Lays `paragraphs` out in a block `width` pixels wide. `maxLines` > 0 stops after that many lines (truncated() tells).
LaidText layoutText(const QStringList& paragraphs, const TextStyle& style, double width, int maxLines = -1);
/// The same for text with '\n' between paragraphs.
LaidText layoutText(const QString& text, const TextStyle& style, double width, int maxLines = -1);

}  // namespace mithnah::text
