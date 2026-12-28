#include "slideshow/slideshow_desk.h"

#include "slideshow/strings_ar.h"

namespace mithnah::slideshow {

namespace {
const QString kPrev = QStringLiteral("prev"), kNext = QStringLiteral("next"), kSmaller = QStringLiteral("smaller"), kLarger = QStringLiteral("larger"),
              kClose = QStringLiteral("close"), kShow = QStringLiteral("show");
}

void wireSlideshowDesk(shell::FeatureHost& host, ReadingSettings* settings, ResumedDeck* resumed) {
    shell::DeskSource source;
    source.now = [&host, resumed] {
        shell::DeskNow now;
        const Slideshow& show = host.state.slideshow();
        const Page* page = show.currentPage();
        if (!page) return now;
        const SlideshowSnapshot& s = show.snapshot();
        now.title = s.deck.title;
        now.headline = strings::pageBadge(s.page, s.pageCount);
        now.heading = page->heading;
        now.text = page->lines;   // the lines the wall draws: the paginator's, cut for the worshippers' screen
        for (const QString& line : {page->subtitle, page->latin})
            if (!line.isEmpty()) now.under << line;
        if (s.blanked) now.note = strings::screenHidden();
        else if (resumed && resumed->pending()) now.note = strings::resumedLine();
        // as on the screen itself: «السابق» at the right, «التالي» at the left
        now.rows = {{{kPrev, strings::prev()}, {kNext, strings::next()}}, {{kSmaller, strings::fontSmaller()}, {kLarger, strings::fontLarger()}, {kClose, strings::close()}}};
        if (s.blanked) now.rows[1].prepend({kShow, strings::showScreen(), true});
        return now;
    };
    source.press = [&host, settings](const QString& id) {
        if (id == kPrev) host.state.slideshowPrev();
        else if (id == kNext) host.state.slideshowNext();
        else if (id == kSmaller) settings->step(-1);
        else if (id == kLarger) settings->step(+1);
        else if (id == kShow) host.state.slideshowBlank(false);
        else if (id == kClose) host.state.slideshowClose();
    };
    host.window.setDeskSource(QString::fromLatin1(shell::ids::kSlideshow), std::move(source));
    QObject::connect(&host.state, &appstate::AppState::changed, &host.window, [&host](int topic, qint64) {
        if (topic == static_cast<int>(appstate::Topic::Slideshow)) host.window.refreshDesk();
    });
    QObject::connect(resumed, &ResumedDeck::changed, &host.window, [&host] { host.window.refreshDesk(); });
}

}  // namespace mithnah::slideshow
