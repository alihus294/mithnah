// Reads the VISUAL order of digit groups in a laid-out line (rulings 581, 585). libfribidi is not the renderer: this lays the string out the
// way the product does (text::layoutText, the bundled UI font, the app's right-to-left base direction) and reads where each character
// really stands (text::LaidText::charSpan, from QTextLine::cursorToX), so it measures what Qt draws and not what a bidi table predicts.
#pragma once

#include <QString>
#include <QStringList>

#include <algorithm>

#include "text/text_layout.h"
#include "text/text_style.h"

namespace testutil {

/// "" when every group of `groups` (found one after the other in line `line` of `shown`) has its digits left to right and the groups stand
/// left to right in the order given; else a sentence that says which group stands where. `digitsInside` false skips the check inside a group
/// (for words, whose letters run right to left). `sequential` false finds every item from the start of the line, not after the previous one
/// (for items whose logical order is not the order asked for: a list drawn in reading order). `pixelSize` and `width` only have to be large
/// enough for one line.
inline QString visualOrderProblem(const QString& shown, const QStringList& groups, int line = 0, bool digitsInside = true, bool sequential = true, int pixelSize = 36,
                                  int width = 6000) {
    using namespace mithnah;
    const text::LaidText laid = text::layoutText(shown, text::uiStyle(pixelSize), width);
    if (laid.lineCount() <= line) return QStringLiteral("laid out in %1 line(s), wanted line %2").arg(laid.lineCount()).arg(line);
    const QString text = laid.lineText(line);
    int from = 0;
    double previousRight = -1e18;
    QString previous;
    for (const QString& g : groups) {
        const int at = text.indexOf(g, sequential ? from : 0);
        if (at < 0) return QStringLiteral("group \"%1\" is not in line \"%2\"").arg(g, text);
        if (sequential) from = at + g.size();
        double left = 1e18, right = -1e18, previousCentre = -1e18;
        for (int i = 0; i < g.size(); ++i) {
            const std::pair<double, double> span = laid.charSpan(line, at + i);
            const double centre = (span.first + span.second) / 2;
            if (digitsInside && centre <= previousCentre)
                return QStringLiteral("the digits of \"%1\" are not left to right: character %2 is at x=%3, the one before it at x=%4").arg(g).arg(i).arg(centre).arg(previousCentre);
            previousCentre = centre;
            left = std::min(left, span.first);
            right = std::max(right, span.second);
        }
        if (left < previousRight - 0.5)
            return QStringLiteral("group \"%1\" (x=%2..%3) stands left of the group \"%4\" typed before it (ends at x=%5)").arg(g).arg(left).arg(right).arg(previous).arg(previousRight);
        previousRight = right;
        previous = g;
    }
    return QString();
}

}  // namespace testutil
