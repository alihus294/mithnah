#include "text/text_layout.h"

#include <QFontMetricsF>
#include <QGlyphRun>
#include <QPainter>
#include <QRawFont>
#include <QTextLayout>
#include <QTextOption>
#include <QVector>

#include <algorithm>

namespace mithnah::text {

LaidText::LaidText() = default;
LaidText::~LaidText() = default;
LaidText::LaidText(LaidText&&) noexcept = default;
LaidText& LaidText::operator=(LaidText&&) noexcept = default;

QTextLine LaidText::textLine(int line) const {
    const LineRef& r = lines_.at(static_cast<size_t>(line));
    return paras_.at(static_cast<size_t>(r.para)).layout->lineAt(r.index);
}

QRectF LaidText::lineBox(int line) const {
    QRectF b = geometry_.box(width_);
    b.translate(0, line * geometry_.pitch);
    return b;
}

double LaidText::lineInset(int line) const { return paras_.at(static_cast<size_t>(lines_.at(static_cast<size_t>(line)).para)).inset; }

double LaidText::lineWidth(int line) const { return textLine(line).naturalTextWidth(); }

QString LaidText::lineText(int line) const {
    const LineRef& r = lines_.at(static_cast<size_t>(line));
    const QTextLayout* layout = paras_.at(static_cast<size_t>(r.para)).layout.get();
    const QTextLine tl = layout->lineAt(r.index);
    return layout->text().mid(tl.textStart(), tl.textLength());
}

std::pair<double, double> LaidText::charSpan(int line, int index) const {
    const QTextLine tl = textLine(line);
    const int pos = tl.textStart() + index;
    const double a = tl.cursorToX(pos, QTextLine::Leading), b = tl.cursorToX(pos, QTextLine::Trailing);
    const double x0 = tl.position().x();
    return {x0 + std::min(a, b), x0 + std::max(a, b)};
}

QRectF LaidText::inkBounds(int line) const {
    const QTextLine tl = textLine(line);
    QRectF ink;
    // Glyph positions of QTextLine::glyphRuns are relative to the layout origin plus the line's own position (verified against a raster scan).
    const QPointF origin = tl.position();
    for (const QGlyphRun& run : tl.glyphRuns()) {
        const QRawFont raw = run.rawFont();
        const QVector<quint32> idx = run.glyphIndexes();
        const QVector<QPointF> pos = run.positions();
        for (int i = 0; i < idx.size() && i < pos.size(); ++i) {
            QRectF g = raw.boundingRect(idx[i]);
            if (g.isEmpty()) continue;
            g.translate(pos[i]);
            ink = ink.isNull() ? g : ink.united(g);
        }
    }
    (void)origin;
    return ink;
}

GlyphStats LaidText::stats(int line) const {
    GlyphStats s;
    for (const QGlyphRun& run : textLine(line).glyphRuns()) {
        s.families.insert(run.rawFont().familyName());
        const QVector<quint32> idx = run.glyphIndexes();
        s.glyphs += idx.size();
        for (quint32 g : idx)
            if (g == 0) ++s.missing;
    }
    return s;
}

GlyphStats LaidText::stats() const {
    GlyphStats s;
    for (int i = 0; i < lineCount(); ++i) s.merge(stats(i));
    return s;
}

void LaidText::paint(QPainter* painter, const QPointF& topLeft) const {
    painter->save();
    painter->setPen(style_.color);
    for (const Para& p : paras_) p.layout->draw(painter, topLeft);
    painter->restore();
}

void LaidText::paintLine(QPainter* painter, const QPointF& topLeft, int line) const {
    painter->save();
    painter->setPen(style_.color);
    textLine(line).draw(painter, topLeft);
    painter->restore();
}

namespace {
/// The bold file is Arabic only: no Latin letter, dash or bracket. Those characters come from the regular file, each run with its whole font said (a layout with
/// formats takes nothing from its own font). Nothing for a text the font has whole, which is every Arabic one.
QVector<QTextLayout::FormatRange> runsWithTheirFont(const QString& text, const TextStyle& style, const QFont& font) {
    QVector<QTextLayout::FormatRange> out;
    if (style.weight == QFont::Normal) return out;
    const QFontMetricsF metrics(font);
    TextStyle plain = style;
    plain.weight = QFont::Normal;
    bool any = false;
    for (int i = 0; i < text.size(); ++i) {
        // the bold file has the digits of "F3" but not the letter: Latin letters and digits go together, so that a key's name has one weight
        const ushort u = text.at(i).unicode();
        const bool latin = u < 0x80 && text.at(i).isLetterOrNumber();
        const bool lacks = latin || (!text.at(i).isSpace() && text.at(i).isPrint() && !metrics.inFont(text.at(i)));
        any = any || lacks;
        if (!out.isEmpty() && out.last().format.fontWeight() == (lacks ? int(QFont::Normal) : int(style.weight))) {
            ++out.last().length;
            continue;
        }
        QTextLayout::FormatRange r;
        r.start = i;
        r.length = 1;
        r.format.setFont(lacks ? makeFont(plain) : font);
        out.append(r);
    }
    if (!any) out.clear();
    return out;
}
}  // namespace

LaidText layoutText(const QStringList& paragraphs, const TextStyle& style, double width, int maxLines) {
    LaidText out;
    out.style_ = style;
    out.width_ = width;
    const QFont font = makeFont(style);
    out.geometry_ = lineGeometry(font, style.snug);
    const LineGeometry& g = out.geometry_;
    const double px = style.pixelSize;

    QTextOption option;
    option.setTextDirection(style.direction);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setAlignment(style.align);

    int lineNo = 0;
    for (const QString& text : paragraphs) {
        if (text.isEmpty()) continue;
        if (maxLines > 0 && lineNo >= maxLines) {
            out.truncated_ = true;
            break;
        }
        LaidText::Para para;
        para.inset = g.inset + (text.at(0).category() == QChar::Mark_NonSpacing ? kOrphanMarkExtraEm * px : 0.0);
        para.layout.reset(new QTextLayout(text, font));
        para.layout->setCacheEnabled(true);
        para.layout->setTextOption(option);
        const QVector<QTextLayout::FormatRange> runs = runsWithTheirFont(text, style, font);
        if (!runs.isEmpty()) para.layout->setFormats(runs);
        para.layout->beginLayout();
        const int paraIndex = static_cast<int>(out.paras_.size());
        int indexInPara = 0;
        int consumed = 0;
        for (;;) {
            // Never create a line we will not place: it would still be drawn by QTextLayout::draw.
            if (maxLines > 0 && lineNo >= maxLines) {
                if (consumed < text.size()) out.truncated_ = true;
                break;
            }
            QTextLine line = para.layout->createLine();
            if (!line.isValid()) break;
            line.setLineWidth(std::max(1.0, width - 2 * para.inset));
            line.setPosition(QPointF(para.inset, lineNo * g.pitch + g.extraTop));
            consumed = line.textStart() + line.textLength();
            out.lines_.push_back({paraIndex, indexInPara});
            ++indexInPara;
            ++lineNo;
        }
        para.layout->endLayout();
        out.paras_.push_back(std::move(para));
    }
    return out;
}

LaidText layoutText(const QString& text, const TextStyle& style, double width, int maxLines) {
    return layoutText(text.split(QLatin1Char('\n')), style, width, maxLines);
}

}  // namespace mithnah::text
