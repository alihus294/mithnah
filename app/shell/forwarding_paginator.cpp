#include "shell/forwarding_paginator.h"

namespace mithnah::shell {

QVector<slideshow::Page> SimplePaginator::paginate(const content::Deck& deck) const {
    QVector<slideshow::Page> pages;
    pages.reserve(deck.slides.size());
    for (int i = 0; i < deck.slides.size(); ++i) {
        const content::Slide& s = deck.slides.at(i);
        slideshow::Page p;
        p.slideIndex = i;
        p.kind = s.kind;
        p.heading = s.heading;
        p.subtitle = s.subtitle;
        p.latin = s.latin;
        if (!s.ar.isEmpty()) p.lines = s.ar.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        pages.push_back(p);
    }
    return pages;
}

}  // namespace mithnah::shell
