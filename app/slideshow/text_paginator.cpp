#include "slideshow/text_paginator.h"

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
                const text::LaidText laid = text::layoutText(QStringList{para}, style, g.stage.width());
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
