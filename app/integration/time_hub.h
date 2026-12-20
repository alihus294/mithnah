// Owns the ONE time source of the process and its file (core/time/file_time_store.h). The wall gets it here; the remote server, the device
// store and the settings' phone-time confirmation (7-INT commit 2) take the same object from Integration::timeSource(), so a correction
// confirmed once applies everywhere.
//
// The last-seen stamp is written once an hour and when the app quits; nothing is written before that. The file is read before the first
// paint (a few hundred bytes), because a confirmed correction decides what the clock shows. A file that cannot be read now is read again
// later, the next minute's tick picks the values up.
//
// Must outlive the window: the wall holds a pointer to the source.
#pragma once

#include <QObject>
#include <QTimer>

#include <memory>

#include "common/clock.h"
#include "log/logger.h"
#include "storage/atomic_file.h"
#include "time/file_time_store.h"
#include "time/time_source.h"

namespace mithnah::integration {

class TimeHub : public QObject {
    Q_OBJECT
public:
    static constexpr int kSaveIntervalMs = 60 * 60 * 1000;

    TimeHub(storage::DurableFiles& files, const common::Clock& osClock, log::Logger& logger, const QString& dataDir, common::UtcMs buildTime,
            QObject* parent = nullptr);

    /// Reads time.json and makes the source for the mosque's zone; null when the zone rules cannot be loaded (the wall then shows Windows'
    /// own clock and the app does not report healthy). Null may be asked again with another zone; after a source, do not.
    time::TimeSource* create(const QString& tzDir, const QString& zone);
    time::TimeSource* source() { return source_.get(); }
    time::FileTimeStore& store() { return store_; }

    /// Once an hour by itself, and on quit.
    void save();
    /// For tests: the hourly timer with another period.
    void startSaving(int intervalMs = kSaveIntervalMs);

private:
    void loadStore();

    bool storeAsked_ = false;   // the file is read once here; what could not be read is loadAgain_'s

    const common::Clock& osClock_;
    log::Logger& logger_;
    QString dataDir_;
    common::UtcMs buildTime_;
    time::FileTimeStore store_;
    std::unique_ptr<time::TimeSource> source_;
    QTimer saveTimer_;
    QTimer loadAgain_;
    int loadAgainMs_ = 2000;
};

}  // namespace mithnah::integration
