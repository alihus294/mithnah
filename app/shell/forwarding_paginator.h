// AppState needs its Paginator at construction, but the real one (app/slideshow, work order 4-3, font metrics + text size) is built by a
// feature. The shell therefore hands AppState this forwarding paginator: it delegates to whatever implementation was installed last, and
// until then to SimplePaginator (one page per source slide), so the slideshow state machine works from the first line of main().
#pragma once

#include "slideshow/paginator.h"

namespace mithnah::shell {

/// One page per source slide: heading/subtitle/latin as the slide has them, the Arabic text split at '\n' into lines. Deterministic, never
/// empty for a deck with slides, keepTogether trivially satisfied. A placeholder for the real paginator, not a layout engine.
class SimplePaginator final : public slideshow::Paginator {
public:
    QVector<slideshow::Page> paginate(const content::Deck& deck) const override;
};

class ForwardingPaginator final : public slideshow::Paginator {
public:
    ForwardingPaginator() : impl_(&fallback_) {}
    /// Installs the real paginator (it must outlive this object or be replaced before it dies); nullptr restores the fallback.
    void setImplementation(const slideshow::Paginator* impl) { impl_ = impl ? impl : &fallback_; }
    bool usingFallback() const { return impl_ == &fallback_; }
    QVector<slideshow::Page> paginate(const content::Deck& deck) const override { return impl_->paginate(deck); }

private:
    SimplePaginator fallback_;
    const slideshow::Paginator* impl_;
};

}  // namespace mithnah::shell
