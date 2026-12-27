// The deterministic paginator (work order 4-3): cuts a deck into pages of at most N laid-out LINES, using the same text engine and the
// same geometry the overlay draws with (reading_layout.h), so "page X of Y" is the same number on the wall, in the session file and on
// the phone, and the same deck at the same size and settings always gives the same pages (DIRECTOR-VERDICT; replaces the old chunker
// plus DOM repagination).
//
//   - A text slide is laid out with text::layoutText at the stage width; every laid-out line is one entry of Page::lines. Consecutive text
//     slides share pages. A paragraph (a phrase of the dua) that has no room left on a page but fits on one starts a new page, so a page ends
//     inside a phrase only where the phrase is longer than a page. The lines of a phrase are of about the same length.
//   - Every other kind (title, section, context, note, opening, step) and every keepTogether slide (Tasbih al-Zahra) is exactly ONE page; its
//     lines are the slide's paragraphs and the overlay shrinks them to fit instead of splitting (a split Tasbih would break the count).
//   - A slide with no text has no page. Page::slideIndex is the first source slide of the page (non-decreasing).
//   - Nothing is trimmed, reordered or normalised (sacred text): the lines of the text pages, concatenated, are exactly the source paragraphs.
// The paginator reads its geometry from a provider on every call, so a changed window size, text size or font scale is picked up by the next
// AppState::repaginateSlideshow() without anything being re-wired. Main thread only (fonts).
#pragma once

#include <functional>

#include "slideshow/paginator.h"
#include "slideshow/reading_layout.h"

namespace mithnah::slideshow {

class TextPaginator final : public Paginator {
public:
    using GeometryProvider = std::function<ReadingGeometry()>;
    explicit TextPaginator(GeometryProvider provider) : provider_(std::move(provider)) {}

    QVector<Page> paginate(const content::Deck& deck) const override { return paginateWith(deck, provider_()); }

    /// The pure function behind it (tests and the library's page badges call it directly).
    static QVector<Page> paginateWith(const content::Deck& deck, const ReadingGeometry& geometry);

private:
    GeometryProvider provider_;
};

}  // namespace mithnah::slideshow
