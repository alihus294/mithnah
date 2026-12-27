#include "slideshow/text_paginator.h"

#include <algorithm>
#include <utility>

#include "text/text_layout.h"
#include "text/text_style.h"

namespace mithnah::slideshow {

namespace {
QStringList paragraphsOf(const QString& ar) {
    QStringList out;
    for (const QString& p : ar.split(QLatin1Char('\n')))
        if (!p.trimmed().isEmpty()) out << p;
    return out;
}

/// `para` in as many lines as it needs in `width`, of about the same length: laid out in the narrowest width that gives no more lines, so that its
/// last word or two do not stand alone on a line. Never a width in which a word would be broken.
text::LaidText balanced(const QString& para, const text::TextStyle& style, int width) {
    const QStringList one{para};
    text::LaidText best = text::layoutText(one, style, width);
    const int lines = best.lineCount();
    if (lines < 2) return best;
    auto holds = [lines](const text::LaidText& t) {
        if (t.lineCount() > lines) return false;
        for (int l = 0; l + 1 < t.lineCount(); ++l)
            if (!t.lineText(l).endsWith(QLatin1Char(' '))) return false;
        return true;
    };
    int low = width / lines, high = width;
    while (high - low > style.pixelSize / 2) {
        const int mid = low + (high - low) / 2;
        text::LaidText t = text::layoutText(one, style, mid);
        if (holds(t)) {
            best = std::move(t);
            high = mid;
        } else {
            low = mid;
        }
    }
    return best;
}
}  // namespace

QVector<Page> TextPaginator::paginateWith(const content::Deck& deck, const ReadingGeometry& g) {
    QVector<Page> pages;
    const text::TextStyle style = text::readingStyle(g.pixelSize);
    const int perPage = std::max(1, g.linesPerPage);
    Page current;
    auto flush = [&]() {
        if (!current.lines.isEmpty()) pages.append(current);
        current = Page();
    };
    for (int i = 0; i < deck.slides.size(); ++i) {
        const content::Slide& s = deck.slides.at(i);
        const QStringList paras = paragraphsOf(s.ar);
        if (s.kind == QLatin1String("text") && !s.keepTogether) {
            if (paras.isEmpty()) continue;
            for (const QString& para : paras) {
                const text::LaidText laid = balanced(para, style, g.stage.width());
                if (laid.lineCount() <= perPage && current.lines.size() + laid.lineCount() > perPage) flush();
                for (int l = 0; l < laid.lineCount(); ++l) {
                    if (current.lines.isEmpty()) {
                        current.slideIndex = i;
                        current.kind = s.kind;
                    }
                    current.lines << laid.lineText(l);
                    if (current.lines.size() >= perPage) flush();
                }
            }
            continue;
        }
        flush();
        if (paras.isEmpty() && s.kind == QLatin1String("text")) continue;
        Page p;
        p.slideIndex = i;
        p.kind = s.kind;
        p.heading = s.heading;
        p.subtitle = s.subtitle;
        p.latin = s.latin;
        p.lines = paras;
        pages.append(p);
    }
    flush();
    return pages;
}

}  // namespace mithnah::slideshow
