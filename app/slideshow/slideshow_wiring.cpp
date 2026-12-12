#include "slideshow/slideshow_wiring.h"

#include <QPointer>
#include <QTimer>

#include "appstate/app_state.h"
#include "slideshow/slideshow_overlay.h"
#include "slideshow/text_paginator.h"

namespace mithnah::slideshow {

namespace {
// Keeps the session file in step with the slideshow: one record per applied change, flushed by a single-shot timer to the next due time
// (never a polling timer), cleared when the deck closes.
class SessionRecorder : public QObject {
public:
    SessionRecorder(shell::FeatureHost& host, QObject* parent) : QObject(parent), host_(host) {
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

    auto* holder = new PaginatorHolder(
        [&host, settings] { return readingGeometry(host.window.size(), host.theme.textScale(), settings->fontScale(), settings->linesPerPage()); },
        host.paginator, window);
    Q_UNUSED(holder);

    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kSlideshow), [&host, settings](QWidget* parent) -> shell::Overlay* {
        return new SlideshowOverlay(&host.state, &host.theme, settings, parent);
    });

    QObject::connect(&host.state, &appstate::AppState::changed, window, [&host](int topic, qint64) {
        if (topic != static_cast<int>(appstate::Topic::Slideshow)) return;
        const QString id = QString::fromLatin1(shell::ids::kSlideshow);
        if (host.state.slideshow().active()) host.overlays().open(id);
        else host.overlays().forceClose(id);
    });

    new SessionRecorder(host, window);
    return w;
}

}  // namespace mithnah::slideshow
