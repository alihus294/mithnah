#include "integration/config_guard.h"

#include <algorithm>

namespace mithnah::integration {

namespace {
constexpr int kMinRetryMs = 50;        // "due now" must not become a busy loop
constexpr int kMaxRetryMs = 60000;     // the store's own longest wait; a clock that jumped must not make it longer
constexpr int kSaveAgainMs = 60000;
}  // namespace

ConfigGuard::ConfigGuard(config::ConfigStore& config, session::SessionStore& session, log::Logger& logger, QObject* parent)
    : QObject(parent), config_(config), session_(session), logger_(logger) {
    retry_.setSingleShot(true);
    saveAgain_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, [this] {
        config_.retryIfDue();
        armRetry();
    });
    connect(&saveAgain_, &QTimer::timeout, this, [this] { remember(session_.restoreNotice()); });
    connect(&config_, &config::ConfigStore::stateChanged, this, &ConfigGuard::onState);
    // the "try again" button of the settings (retryNow) and a saved change can also end the wait
    connect(&config_, &config::ConfigStore::changed, this, [this](const config::ConfigChange&) { armRetry(); });
}

void ConfigGuard::start() { onState(); }

void ConfigGuard::armRetry() {
    const std::int64_t due = config_.retryDueInMs();
    if (due < 0) retry_.stop();
    else retry_.start(static_cast<int>(std::clamp<std::int64_t>(due, kMinRetryMs, kMaxRetryMs)));
}

void ConfigGuard::onState() {
    armRetry();
    const config::ConfigHealth health = config_.health();
    const bool waiting = config_.retryPending();
    const int now = static_cast<int>(health) * 2 + (waiting ? 1 : 0);
    if (now == seen_) return;
    const bool first = seen_ < 0;
    seen_ = now;
    const bool foreign = health == config::ConfigHealth::RestoredFromBackup || health == config::ConfigHealth::Defaults;
    if (!first || foreign)
        logger_.warning(QStringLiteral("config"), QStringLiteral("health=%1 state=%2 waiting=%3").arg(static_cast<int>(health)).arg(static_cast<int>(config_.state())).arg(waiting));
    live_ = foreign;
    if (foreign && !waiting) remember(true);
    refresh();
}

void ConfigGuard::readSavedNotice() {
    savedRead_ = true;
    refresh();
}

void ConfigGuard::settingsOpened() {
    live_ = false;
    if (savedRead_ || visible_) remember(false);
    refresh();
}

void ConfigGuard::remember(bool notice) {
    savedRead_ = true;
    const common::Status s = session_.setRestoreNotice(notice);
    if (s.ok()) return;
    logger_.warning(QStringLiteral("config"), QStringLiteral("restore notice not saved: %1").arg(QString::fromStdString(s.error().code)));
    saveAgain_.start(kSaveAgainMs);
}

void ConfigGuard::refresh() {
    const bool show = live_ || (savedRead_ && session_.restoreNotice());
    if (show == visible_) return;
    visible_ = show;
    emit noticeChanged(show);
}

}  // namespace mithnah::integration
