#include "slideshow/slideshow.h"

#include <algorithm>

namespace mithnah::slideshow {

namespace {

DeckInfo infoOf(const content::Deck& d) { return DeckInfo{d.kind, d.id, d.title, d.subtitle, d.source}; }

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

}  // namespace

common::Result<bool> Slideshow::open(content::Deck deck, int startPage) {
    if (deck.id.isEmpty()) return common::Error{errors::kBadDeck, "deck has no id"};
    QVector<Page> pages = paginator_.paginate(deck);
    if (pages.isEmpty()) return common::Error{errors::kEmptyDeck, "deck has no pages"};
    if (pages.size() > kMaxPages) return common::Error{errors::kTooManyPages, "deck has too many pages"};

    SlideshowSnapshot next;
    next.active = true;
    next.deck = infoOf(deck);
    next.pageCount = static_cast<int>(pages.size());
    next.page = clampInt(startPage, 0, next.pageCount - 1);
    next.blanked = false;

    // The same deck, the same pages, the same place: nothing to tell anyone.
    const bool same = snap_ == next && deck_ == deck && pages_ == pages;
    deck_ = std::move(deck);
    pages_ = std::move(pages);
    snap_ = next;
    return !same;
}

bool Slideshow::close() {
    if (!snap_.active) return false;
    snap_ = SlideshowSnapshot();
    deck_ = content::Deck();
    pages_.clear();
    return true;
}

bool Slideshow::navigate(int target) {
    if (!snap_.active) return false;
    const int page = clampInt(target, 0, snap_.pageCount - 1);
    const bool changed = page != snap_.page || snap_.blanked;
    snap_.page = page;
    snap_.blanked = false;
    return changed;
}

bool Slideshow::next() { return navigate(snap_.page + 1); }
bool Slideshow::prev() { return navigate(snap_.page - 1); }
bool Slideshow::first() { return navigate(0); }
bool Slideshow::last() { return navigate(snap_.pageCount - 1); }
bool Slideshow::goTo(int page) { return navigate(page); }

bool Slideshow::blank(std::optional<bool> on) {
    if (!snap_.active) return false;
    const bool value = on ? *on : !snap_.blanked;
    const bool changed = value != snap_.blanked;
    snap_.blanked = value;
    return changed;
}

bool Slideshow::repaginate() {
    if (!snap_.active) return false;
    QVector<Page> pages = paginator_.paginate(deck_);
    if (pages.isEmpty() || pages.size() > kMaxPages) return false;

    const Page& oldPage = pages_.at(snap_.page);
    int oldFirst = snap_.page;
    while (oldFirst > 0 && pages_.at(oldFirst - 1).slideIndex == oldPage.slideIndex) --oldFirst;
    const int offset = snap_.page - oldFirst;

    int target = -1;
    int count = 0;
    for (int i = 0; i < pages.size(); ++i) {
        if (pages.at(i).slideIndex == oldPage.slideIndex) {
            if (target < 0) target = i;
            ++count;
        }
    }
    if (target < 0) {
        // The slide has no page of its own any more (merged into an earlier one): the last page that starts at or before it.
        target = 0;
        for (int i = 0; i < pages.size(); ++i) {
            if (pages.at(i).slideIndex <= oldPage.slideIndex) target = i;
        }
    } else {
        target += std::min(offset, count - 1);
    }

    SlideshowSnapshot next = snap_;
    next.pageCount = static_cast<int>(pages.size());
    next.page = clampInt(target, 0, next.pageCount - 1);
    const bool changed = next != snap_ || !(pages.at(next.page) == oldPage);   // the phone shows the page's text: other lines are news, too
    pages_ = std::move(pages);
    snap_ = next;
    return changed;
}

}  // namespace mithnah::slideshow
