// The slideshow state machine (old src/main/slideshow/index.js, rebuilt; spec-content-slideshow-remote.md "Slideshow state machine").
//
// One deck at a time, shown as PAGES from an injected Paginator. Commands: open, close, next, prev, first, last, goTo (clamped), blank
// (explicit or toggle). Rules kept from the old module:
//   - open replaces any open deck, starts at page 0 (or a given page, clamped: crash-resume), unblanked; a deck with no pages is refused;
//   - goTo clamps to [0, pageCount-1]; every navigation (next, prev, first, last, goTo) clears blank, even when the page does not move;
//   - blank with `on` sets it, without it toggles;
//   - every command on a closed slideshow does nothing.
// Rules fixed from the old module (defects 9, 10, 11, 16): every command returns whether the visible state really changed, so callers
// broadcast only real changes (NEXT on the last page with no blank layer is a no-op); GOTO exists for every caller; the arguments are
// typed (no NaN, no non-boolean `on`); a change hands out a small value snapshot, never the page list.
//
// "Changed" means the snapshot differs: active, deck info, page, pageCount or blanked; for repaginate() also the text of the shown page.
//
// Plain C++ (no QObject): AppState (core/appstate) owns it, numbers the changes and notifies observers. Main thread only.
#pragma once

#include <QString>
#include <QVector>

#include <optional>

#include "common/result.h"
#include "content/deck.h"
#include "slideshow/paginator.h"

namespace mithnah::slideshow {

/// Protocol bounds ($defs/Slideshow): pageCount <= 100000.
inline constexpr int kMaxPages = 100000;

namespace errors {
inline constexpr const char kBadDeck[] = "slideshow.bad_deck";        ///< no id
inline constexpr const char kEmptyDeck[] = "slideshow.empty_deck";    ///< the paginator produced no page
inline constexpr const char kTooManyPages[] = "slideshow.too_many_pages";
}  // namespace errors

struct DeckInfo {
    content::DeckKind kind = content::DeckKind::Dua;   ///< the real kind of the deck (never rewritten by a caller)
    QString id;
    QString title;
    QString subtitle;
    QString source;
};
inline bool operator==(const DeckInfo& a, const DeckInfo& b) {
    return a.kind == b.kind && a.id == b.id && a.title == b.title && a.subtitle == b.subtitle && a.source == b.source;
}

/// What wall and phone are told. page is 0-based; when not active: page 0, pageCount 0, blanked false, empty deck info.
struct SlideshowSnapshot {
    bool active = false;
    DeckInfo deck;
    int page = 0;
    int pageCount = 0;
    bool blanked = false;
};
inline bool operator==(const SlideshowSnapshot& a, const SlideshowSnapshot& b) {
    return a.active == b.active && a.deck == b.deck && a.page == b.page && a.pageCount == b.pageCount && a.blanked == b.blanked;
}
inline bool operator!=(const SlideshowSnapshot& a, const SlideshowSnapshot& b) { return !(a == b); }

class Slideshow {
public:
    /// `paginator` outlives the slideshow.
    explicit Slideshow(const Paginator& paginator) : paginator_(paginator) {}

    const SlideshowSnapshot& snapshot() const { return snap_; }
    bool active() const { return snap_.active; }
    int page() const { return snap_.page; }
    int pageCount() const { return snap_.pageCount; }
    bool blanked() const { return snap_.blanked; }
    /// The page to draw; nullptr when closed. The pointer is valid until the next command.
    const Page* currentPage() const { return snap_.active ? &pages_.at(snap_.page) : nullptr; }
    const Page* pageAt(int index) const { return index >= 0 && index < pages_.size() ? &pages_.at(index) : nullptr; }
    /// The open deck (nullptr when closed): the app needs its slides (for example to repaginate with another text size).
    const content::Deck* deck() const { return snap_.active ? &deck_ : nullptr; }

    /// Opens `deck`, replacing any open deck. startPage is clamped. The result says whether the visible state changed (opening the
    /// very same deck again at page 0, unblanked, with the same pages changes nothing).
    common::Result<bool> open(content::Deck deck, int startPage = 0);

    bool close();
    bool next();
    bool prev();
    bool first();
    bool last();
    bool goTo(int page);
    /// `on` set: explicit; absent: toggle.
    bool blank(std::optional<bool> on = std::nullopt);

    /// Pages again with the paginator's current settings (the operator changed the text size). Keeps the reader's place: the first page
    /// of the same source slide, advanced by the offset inside that slide's pages when they still exist. Blank is kept. False when
    /// closed, when the paginator now returns nothing (the old pages stay), or when page, pageCount and the shown page's text did not change.
    bool repaginate();

private:
    bool navigate(int target);

    const Paginator& paginator_;
    content::Deck deck_;
    QVector<Page> pages_;
    SlideshowSnapshot snap_;
};

}  // namespace mithnah::slideshow
