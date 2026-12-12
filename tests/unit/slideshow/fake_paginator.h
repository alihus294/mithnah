// A deterministic line-count paginator for tests: honours the whole Paginator contract (core/slideshow/paginator.h) without any font.
// Text slides are cut into lines (split on '\n', trimmed, empty lines dropped) and packed `maxLines` per page across consecutive text
// slides; every other kind, and every keepTogether slide, is its own page. `calls` counts how often the state machine asked.
#pragma once

#include <QStringList>

#include "slideshow/paginator.h"

namespace slideshowtest {

class LinePaginator final : public mithnah::slideshow::Paginator {
public:
    explicit LinePaginator(int maxLines = 2) : maxLines(maxLines) {}

    QVector<mithnah::slideshow::Page> paginate(const mithnah::content::Deck& deck) const override {
        ++calls;
        using mithnah::slideshow::Page;
        if (forceEmpty) return {};
        QVector<Page> pages;
        Page current;
        auto flush = [&]() {
            if (!current.lines.isEmpty()) pages.append(current);
            current = Page();
        };
        for (int i = 0; i < deck.slides.size(); ++i) {
            const mithnah::content::Slide& s = deck.slides.at(i);
            QStringList lines;
            for (const QString& l : s.ar.split(QLatin1Char('\n'))) {
                const QString t = l.trimmed();
                if (!t.isEmpty()) lines << t;
            }
            if (s.kind == QLatin1String("text") && !s.keepTogether) {
                for (const QString& l : lines) {
                    if (current.lines.isEmpty()) {
                        current.slideIndex = i;
                        current.kind = s.kind;
                    }
                    current.lines << l;
                    if (current.lines.size() >= maxLines) flush();
                }
                continue;
            }
            flush();
            if (lines.isEmpty() && s.kind == QLatin1String("text")) continue;  // an empty text slide has no page
            Page p;
            p.slideIndex = i;
            p.kind = s.kind;
            p.heading = s.heading;
            p.subtitle = s.subtitle;
            p.latin = s.latin;
            p.lines = lines;
            pages.append(p);
        }
        flush();
        if (extraPages > 0) {
            for (int i = 0; i < extraPages; ++i) pages.append(pages.isEmpty() ? Page() : pages.last());
        }
        return pages;
    }

    int maxLines;
    bool forceEmpty = false;
    int extraPages = 0;
    mutable int calls = 0;
};

inline mithnah::content::Deck makeDeck(const QString& id, int textLines, mithnah::content::DeckKind kind = mithnah::content::DeckKind::Dua) {
    using namespace mithnah::content;
    Deck d;
    d.kind = kind;
    d.id = id;
    d.title = QStringLiteral("عنوان ") + id;
    d.subtitle = QStringLiteral("فرعي");
    d.source = QStringLiteral("مصدر");
    Slide t;
    t.kind = QStringLiteral("title");
    t.ar = d.title;
    t.subtitle = d.subtitle;
    d.slides.append(t);
    for (int i = 1; i <= textLines; ++i) {
        Slide s;
        s.kind = QStringLiteral("text");
        s.ar = QStringLiteral("سطر %1").arg(i);
        d.slides.append(s);
    }
    return d;
}

}  // namespace slideshowtest
