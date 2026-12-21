#include "wall/wall_controller.h"

namespace mithnah::wall {

WallController::WallController(WallControllerOptions options, QObject* parent)
    : QObject(parent), options_(std::move(options)), data_(std::move(options_.data)), osClock_(*options_.osClock) {
    ctx_.config = options_.config->config();
    ctx_.data = &data_;
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);   // a countdown second must not drift by the coarse timer's 5 %
    connect(&timer_, &QTimer::timeout, this, &WallController::tick);
    connect(options_.config, &config::ConfigStore::changed, this, [this](const config::ConfigChange&) { onConfig(); });
    connect(options_.config, &config::ConfigStore::stateChanged, this, [this] { onConfig(); });
    time_ = options_.timeSource;
    rebuildCalendar();
    applyZone();
}

void WallController::rebuildCalendar() {
    const config::Config& c = ctx_.config;
    const QString key = c.calendar + QLatin1Char('|') +
                        (c.hijriCorrection ? QStringLiteral("%1/%2/%3").arg(c.hijriCorrection->year).arg(c.hijriCorrection->month).arg(c.hijriCorrection->deltaDays) : QString());
    if (calendar_ && key == calendarKey_) return;
    const auto parsed = hijri::parseCalendarId(c.calendar.toStdString());
    const hijri::CalendarId id = parsed ? parsed->id : hijri::CalendarId::Jafari;
    std::optional<hijri::MonthCorrection> corr;
    if (c.hijriCorrection) corr = hijri::MonthCorrection{c.hijriCorrection->year, c.hijriCorrection->month, c.hijriCorrection->deltaDays};
    auto made = hijri::HijriCalendar::create(id, {}, corr);
    if (!made.ok() && corr) made = hijri::HijriCalendar::create(id, {}, std::nullopt);   // a faulty correction must not hide the date
    if (made.ok()) calendar_ = std::move(made.value());
    else calendar_.reset();
    calendarKey_ = key;
    ctx_.calendar = calendar_ ? &*calendar_ : nullptr;
}

void WallController::applyZone() {
    const QString name = ctx_.config.zone;
    if (name == zoneName_ && (time_ != nullptr)) return;
    zoneName_ = name;
    if (data_.tzDir.isEmpty()) return;
    auto zone = time::loadZone(data_.tzDir, name);
    if (!zone.ok()) return;   // keep the previous zone (or the OS clock's own fields)
    if (time_) {
        time_->setZone(std::move(zone.value()));
    } else if (options_.makeTimeSource) {
        time_ = options_.makeTimeSource(name);   // one source for the wall and for everybody who asks how far its time can be trusted
    } else {
        ownTime_ = std::make_unique<time::TimeSource>(osClock_, std::move(zone.value()), options_.buildTime, store_);
        time_ = ownTime_.get();
    }
}

Moment WallController::moment() {
    Moment m;
    if (time_) {
        const time::TimeReading r = time_->read();
        m.utc = r.utc;
        m.wall = r.wall;
        m.offsetSeconds = r.zoneOffsetSeconds;
        m.warnings = r.warnings;
        m.tied = r.tied;
        ctx_.zone = &time_->zone();
    } else {
        const common::ClockReading r = osClock_.read();
        m.utc = r.utc;
        m.wall = r.wall;
        m.offsetSeconds = r.osOffsetSeconds;
        m.noTimeSource = true;   // Windows' own time, no zone rules, no checks: said on the wall (ruling 105)
        ctx_.zone = nullptr;
    }
    return m;
}

void WallController::onConfig() {
    ctx_.config = options_.config->config();
    rebuildCalendar();
    applyZone();
    emit configApplied();
    if (started_) tick();
}

void WallController::setRestoreWarning(bool on) {
    if (ctx_.restoreWarning == on) return;
    ctx_.restoreWarning = on;
    if (started_) tick();
}

void WallController::setRestoreIncomplete(bool on) {
    if (ctx_.restoreIncomplete == on) return;
    ctx_.restoreIncomplete = on;
    if (started_) tick();
}

void WallController::setSecurityFile(bool on) {
    if (ctx_.securityFile == on) return;
    ctx_.securityFile = on;
    if (started_) tick();
}

void WallController::setUpdateNote(UpdateNote note) {
    if (ctx_.updateNote == note) return;
    ctx_.updateNote = note;
    if (started_) tick();
}

void WallController::start() {
    started_ = true;
    tick();
}

void WallController::tick() {
    ++ticks_;
    const Moment m = moment();
    WallComputation next = computeWall(ctx_, m);
    const unsigned groups = ticks_ == 1 || !started_ ? ~0u : changedGroups(last_.state, next.state);
    last_ = std::move(next);
    if (options_.theme) options_.theme->setAutoOccasion(last_.state.autoOccasion);
    if (options_.state) options_.state->setPrayerSchedule(last_.schedule);
    timer_.start(static_cast<int>(std::min<qint64>(last_.nextChangeMs, 60000)));
    if (groups != kGroupNone) emit changed(groups);
}

}  // namespace mithnah::wall
