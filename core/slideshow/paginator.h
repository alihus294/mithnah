// The seam between the slideshow state machine and text layout (work order 4-0 / 4-3). Core never measures text: pages are produced by
// an injected Paginator (app/slideshow implements it with real font metrics and the configured text size; tests use a fake). The
// slideshow's unit is the PAGE, not the source slide, so the wall, the page badge and the phone always agree on "page X of Y".
//
// Contract every Paginator must keep (the state machine relies on it, tests/unit/slideshow checks the fake against it):
//   - deterministic: the same deck and the same settings always give the same pages, in the same order;
//   - at least one page for a deck with at least one slide, and no empty page;
//   - a slide with keepTogether (content/deck.h; Tasbih al-Zahra) is exactly one page, never split, never merged with a neighbour;
//   - Page::slideIndex is the index of the source slide the page shows (non-decreasing), so a repagination can keep the reader's place;
//   - a non-text slide (title, section, context, note, opening, step) is its own page; consecutive text slides may share a page.
#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "content/deck.h"

namespace mithnah::slideshow {

struct Page {
    int slideIndex = 0;     ///< the (first) source slide shown
    QString kind;           ///< that slide's kind
    QString heading;
    QString subtitle;
    QString latin;
    QStringList lines;      ///< the text lines of the page (a title page may have none: its text is `heading`/`subtitle`)
};
inline bool operator==(const Page& a, const Page& b) {
    return a.slideIndex == b.slideIndex && a.kind == b.kind && a.heading == b.heading && a.subtitle == b.subtitle &&
           a.latin == b.latin && a.lines == b.lines;
}

class Paginator {
public:
    virtual ~Paginator() = default;
    virtual QVector<Page> paginate(const content::Deck& deck) const = 0;
};

}  // namespace mithnah::slideshow
