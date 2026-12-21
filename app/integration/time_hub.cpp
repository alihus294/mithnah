#include "integration/time_hub.h"

#include <QDir>

#include <algorithm>

namespace mithnah::integration {

TimeHub::TimeHub(storage::DurableFiles& files, const common::Clock& osClock, log::Logger& logger, const QString& dataDir, common::UtcMs buildTime,
                 QObject* parent)
    : QObject(parent), osClock_(osClock), logger_(logger), dataDir_(dataDir), buildTime_(buildTime), store_(files, dataDir + QStringLiteral("/time.json")) {
    saveTimer_.setTimerType(Qt::VeryCoarseTimer);
    connect(&saveTimer_, &QTimer::timeout, this, &TimeHub::save);
    loadAgain_.setSingleShot(true);
    connect(&loadAgain_, &QTimer::timeout, this, &TimeHub::loadStore);
}

time::TimeSource* TimeHub::create(const QString& tzDir, const QString& zone) {
    if (!storeAsked_) loadStore();
    storeAsked_ = true;
    auto rules = time::loadZone(tzDir, zone);
    if (!rules.ok()) {
        logger_.warning(QStringLiteral("time"), QStringLiteral("no shared time source: %1").arg(QString::fromStdString(rules.error().code)));
        return nullptr;
    }
    source_ = std::make_unique<time::TimeSource>(osClock_, std::move(rules.value()), buildTime_, store_);
    // Every set clock judged is one line (M-J plan 2.4): what the wall did with it, by its outcome's name, NotAbsorbed included. A warning on purpose:
    // the app's log keeps warnings and above only.
    source_->setJumpObserver([this](const time::ClockJump& j) {
        logger_.warning(QStringLiteral("time"), QStringLiteral("event=time.jump outcome=%1 step_ms=%2 number=%3")
                                                    .arg(QLatin1String(time::outcomeName(j.outcome)))
                                                    .arg(qlonglong(j.stepMs))
                                                    .arg(qulonglong(j.number)));
    });
    startSaving();
    return source_.get();
}

void TimeHub::loadStore() {
    const common::Status s = store_.load();
    if (s.ok()) return;
    logger_.warning(QStringLiteral("time"), QStringLiteral("time.json not read: %1").arg(QString::fromStdString(s.error().code)));
    loadAgain_.start(loadAgainMs_);
    loadAgainMs_ = std::min(loadAgainMs_ * 2, 60000);
}

void TimeHub::startSaving(int intervalMs) { saveTimer_.start(intervalMs); }

void TimeHub::save() {
    if (!store_.dirty()) return;
    QDir().mkpath(dataDir_);   // a first run that saved nothing yet has no folder
    const common::Status s = store_.flush();
    if (!s.ok()) logger_.warning(QStringLiteral("time"), QStringLiteral("time.json not written: %1").arg(QString::fromStdString(s.error().code)));
}

}  // namespace mithnah::integration
