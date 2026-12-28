#include "slideshow/slideshow_wiring.h"

#include <QPointer>

#include <memory>
#include <QTimer>

#include "appstate/app_state.h"
#include "library/library_service.h"
#include "slideshow/slideshow_desk.h"
#include "slideshow/slideshow_overlay.h"
#include "slideshow/text_paginator.h"

namespace mithnah::slideshow {

namespace {
// Keeps the session file in step with the slideshow: one record per applied change, flushed by a single-shot timer to the next due time
// (never a polling timer), cleared when the deck closes.
class SessionRecorder : public QObject {
public:
    /// `resumed`: the close that gives the wall back (UX-B4) keeps the place the file already holds; every other close clears it.
    SessionRecorder(shell::FeatureHost& host, ResumedDeck* resumed, QObject* parent) : QObject(parent), host_(host), resumed_(resumed) {
        timer_.setSingleShot(true);
        connect(&timer_, &QTimer::timeout, this, [this] { flushDue(); });
        connect(&host_.state, &appstate::AppState::changed, this, [this](int topic, qint64) {
            if (topic != static_cast<int>(appstate::Topic::Slideshow)) return;
            record();
        });
    }

private:
    void record() {
        const slideshow::SlideshowSnapshot& s = host_.state.slideshow().snapshot();
        if (!s.active && resumed_ && resumed_->givingBack()) return;   // the place stays as it is stored: the next start can offer it again
        const common::Status st = s.active ? host_.session.record(s.deck.id, s.page) : host_.session.clear();
        if (!st.ok()) host_.logger.warning(QStringLiteral("session"), QStringLiteral("record: %1").arg(QString::fromStdString(st.error().code)));
        arm();
    }
    void flushDue() {
        const common::Status st = host_.session.flushIfDue();
        if (!st.ok()) host_.logger.warning(QStringLiteral("session"), QStringLiteral("flush: %1").arg(QString::fromStdString(st.error().code)));
        arm();
    }
    void arm() {
        const std::int64_t ms = host_.session.msUntilFlushDue();
        if (ms < 0) return;
        timer_.start(static_cast<int>(std::max<std::int64_t>(ms, 1)));
    }

    shell::FeatureHost& host_;
    QPointer<ResumedDeck> resumed_;
    QTimer timer_;
};

// Owns the real paginator for the window's lifetime and takes it out of the shell's forwarding object before it dies.
class PaginatorHolder : public QObject {
public:
    PaginatorHolder(TextPaginator::GeometryProvider provider, shell::ForwardingPaginator& forwarding, QObject* parent)
        : QObject(parent), paginator_(std::move(provider)), forwarding_(forwarding) {
        forwarding_.setImplementation(&paginator_);
    }
    ~PaginatorHolder() override { forwarding_.setImplementation(nullptr); }

private:
    TextPaginator paginator_;
    shell::ForwardingPaginator& forwarding_;
};
}  // namespace

SlideshowWiring wireSlideshow(shell::FeatureHost& host) {
    SlideshowWiring w;
    QWidget* window = &host.window;
    auto* settings = new ReadingSettings(window);
    w.settings = settings;
    // Whoever changes the reading size (a key, a button, a phone, the stored value at the start), the open deck is cut again, once, and the
    // screen and the phones hear of it, also where the page and its number stay the same.
    QObject::connect(settings, &ReadingSettings::changed, window, [&host] { host.state.repaginateSlideshow(true); });

    auto* holder = new PaginatorHolder(
        [&host, settings] { return readingGeometry(host.window.size(), host.theme.textScale(), settings->fontScale()); },
        host.paginator, window);
    Q_UNUSED(holder);

    // A deck that came back by itself after a restart gives the wall back after kResumedGiveBackMs without a key or a click (UX-B4, ruling 819).
    auto* resumedDeck = new ResumedDeck(host.clock, [&host] { host.state.slideshowClose(); }, window);
    w.resumed = resumedDeck;
    // From the first key or click (the deck's own filter), or when the deck is closed or another one opens, it is an ordinary deck. So is a slideshow command of a
    // paired phone (ruling 822): PhoneRemote tells the overlay manager of exactly those (OverlayManager::noteActivity, ruling 146: only a slideshow command while the
    // slideshow is on top, never a phone that merely connects or asks for status), and «next» on the last page counts like any other. A re-layout of the deck
    // (text size, display mode) is no command and settles nothing.
    QObject::connect(&host.overlays(), &shell::OverlayManager::activityNoted, resumedDeck, [resumedDeck] { resumedDeck->settle(); });
    QObject::connect(&host.state, &appstate::AppState::changed, resumedDeck, [&host, resumedDeck](int topic, qint64) {
        if (topic != static_cast<int>(appstate::Topic::Slideshow) || !resumedDeck->pending()) return;
        const slideshow::SlideshowSnapshot& s = host.state.slideshow().snapshot();
        if (!s.active || s.deck.id != resumedDeck->deckId()) resumedDeck->settle();
    });

    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kSlideshow), [&host, settings, resumedDeck](QWidget* parent) -> shell::Overlay* {
        auto* overlay = new SlideshowOverlay(&host.state, &host.theme, settings, parent);
        overlay->setResumedDeck(resumedDeck);
        overlay->setClock(&host.clock, [&host] { return host.config.config().clockFormat == QLatin1String("12"); }, [&host] { return host.timeTrust(); });
        return overlay;
    });

    QObject::connect(&host.state, &appstate::AppState::changed, window, [&host](int topic, qint64) {
        if (topic != static_cast<int>(appstate::Topic::Slideshow)) return;
        const QString id = QString::fromLatin1(shell::ids::kSlideshow);
        if (host.state.slideshow().active()) host.overlays().open(id);
        else host.overlays().forceClose(id);
    });

    wireSlideshowDesk(host, settings, resumedDeck);

    new SessionRecorder(host, resumedDeck, window);

    // The library feature (registered before this one: directory order) owns the prefs file and the deck library. Without it the slideshow
    // still works: the font scale simply is not remembered and there is no crash-resume.
    if (auto* lib = library::LibraryService::find(window)) {
        settings->setPersist([&host, lib, settings](double v) {
            const common::Status st = lib->saveFontScale(v);
            if (st.ok()) return;
            if (settings->byPhone()) host.logger.warning(QStringLiteral("slideshow"), QStringLiteral("the text size a phone chose was not saved: %1").arg(QString::fromStdString(st.error().code)));
            else host.errors().show(st.error(), host.config.config().supportContact);
        });
        auto resumed = std::make_shared<bool>(false);
        auto onLoaded = [&host, settings, lib, resumed, resumedDeck] {
            settings->adoptFontScale(lib->savedFontScale());   // an open deck follows (ReadingSettings::changed)
            if (*resumed) return;
            *resumed = true;
            // Crash-resume (DIRECTOR-VERDICT): a deck that was open less than 30 minutes ago comes back on its page. Not when something already
            // opened a deck (the phone was faster than the library load).
            if (host.state.slideshow().active()) return;
            const session::ResumeDecision d = host.session.resume([lib](const QString& id) { return lib->pageCountById(id); });
            if (!d.point) {
                host.logger.info(QStringLiteral("session"), QStringLiteral("no resume (reason %1)").arg(static_cast<int>(d.skip)));
                return;
            }
            // The wall's line is what the room must see first: with a time warning to show at this start the deck stays closed. The place is kept in the file.
            // No time source at all is the wall's own «no clock to trust» line (FeatureHost::timeTrust() says Trusted then, as there is nothing to compare with): a warning here.
            if (!host.timeSource() || host.timeTrust() != time::TimeTrust::Trusted) {
                host.logger.info(QStringLiteral("session"), QStringLiteral("no resume (the wall has a time warning to show)"));
                return;
            }
            resumedDeck->begin(d.point->deckId);   // before the open: the screen made by it already knows it is a resumed one
            if (!lib->openById(d.point->deckId, d.point->page)) {
                resumedDeck->settle();
                host.logger.warning(QStringLiteral("session"), QStringLiteral("resume of %1 failed").arg(d.point->deckId));
            }
        };
        QObject::connect(lib, &library::LibraryService::loaded, window, onLoaded);
        if (lib->isLoaded()) onLoaded();
    }
    return w;
}

}  // namespace mithnah::slideshow
