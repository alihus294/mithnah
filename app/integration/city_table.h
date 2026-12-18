// The offline city list for the phone (remote/server/city_directory.h). Reading it is 2 MB and about a second on a weak PC, so it is never
// read on the wall's thread (plan 3 of 1.0.2, ruling 126: 1078 ms measured there). A phone that pairs or authenticates starts the read on a
// thread of its own (preload); until it is done the phone's city commands answer Busy (ready() is false) and the next tap works. Most walls
// never have a phone, and never load it: it costs about 3 MB of memory.
//
// Thread rules: every member is used on the thread that made the table, which is the wall's. The loader runs on the worker and touches nothing
// of the table. The worker posts its result back only while the table exists (the guard below, as Integration::runDetached does it): the
// destructor clears the owner under the same lock, so a table destroyed mid-read drops the result, and the worker ends on its own.
#pragma once

#include <QMutex>
#include <QObject>
#include <QString>
#include <QtGlobal>

#include <functional>
#include <memory>
#include <optional>

#include "common/result.h"
#include "log/logger.h"
#include "remote/server/city_directory.h"

namespace mithnah::integration {

class CityTable final : public QObject, public remote::CityDirectory {
public:
    /// Runs on the worker thread. Error codes are logged as "city list: <code>".
    using Loader = std::function<common::Result<remote::JsonCityDirectory>()>;

    /// Reads `file` (content/data/cities.json) when preload() is first called.
    CityTable(QString file, log::Logger& logger);
    /// The same with another reader; tests use it to know which thread it runs on and when it ends.
    CityTable(Loader loader, log::Logger& logger);
    ~CityTable() override;

    /// Nothing until the list is ready(): these never read the file and never wait.
    QVector<remote::City> search(const QString& query, int limit) const override;
    std::optional<remote::City> byId(int id) const override;
    std::optional<remote::City> nearest(double lat, double lng) const override;

    bool ready() const override { return table_ != nullptr; }
    bool failed() const override { return failed_; }
    void warm() const override { preload(); }
    /// Starts the one read on a background thread unless it was started before (loading, loaded or failed: nothing happens). Does not block.
    void preload() const;

    /// Called once on the table's thread when the list has just become ready (never when the read failed, never after destruction). The phone
    /// remote uses it to push the dashboard: location.cityId is null until then and the city's id after it, the same for every phone.
    void setOnReady(std::function<void()> onReady) { onReady_ = std::move(onReady); }

    bool isLoaded() const { return ready(); }
    /// The city exactly at this point; nothing while the list is not loaded (it is never loaded for this).
    std::optional<int> cityAt(double lat, double lng) const;

    /// The reader of the real file.
    static Loader fileLoader(QString file);

private:
    struct Guard {
        explicit Guard(CityTable* o) : owner(o) {}
        QMutex m;   // not std::mutex: MinGW's win32 thread model has none
        CityTable* owner;
    };
    struct Outcome {
        std::shared_ptr<const remote::JsonCityDirectory> table;   // null: the read failed
        QString error;
        qint64 ms = 0;      // the read's own wall-clock time on the worker
        qint64 cpuMs = -1;  // its CPU time (-1: unknown)
    };
    /// On the table's thread, from the worker's queued call.
    void finish(const Outcome& outcome) const;

    Loader loader_;
    std::function<void()> onReady_;
    log::Logger& logger_;
    std::shared_ptr<Guard> guard_;
    mutable bool started_ = false;
    mutable bool failed_ = false;
    mutable std::shared_ptr<const remote::JsonCityDirectory> table_;
    // cityAt is asked on every refresh, for the same point
    mutable double lat_ = 0, lng_ = 0;
    mutable std::optional<std::optional<int>> at_;
};

}  // namespace mithnah::integration
