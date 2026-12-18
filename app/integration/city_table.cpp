#include "integration/city_table.h"

#include <QElapsedTimer>
#include <QFile>
#include <QMutexLocker>
#include <QThread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#endif

namespace mithnah::integration {

namespace {

/// CPU time (user + kernel) of the calling thread in ms, or -1 when the platform cannot say. On Windows it ticks at the scheduler's 15.6 ms.
qint64 threadCpuMs() {
#ifdef Q_OS_WIN
    FILETIME created, exited, kernel, user;
    if (!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user)) return -1;
    const auto ticks = [](const FILETIME& f) { return (static_cast<quint64>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };   // 100 ns
    return static_cast<qint64>((ticks(kernel) + ticks(user)) / 10000);
#else
    timespec ts;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return -1;
    return static_cast<qint64>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
#endif
}

}  // namespace

CityTable::Loader CityTable::fileLoader(QString file) {
    return [file = std::move(file)] {
        QFile f(file);
        return remote::JsonCityDirectory::fromJson(f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray());
    };
}

CityTable::CityTable(QString file, log::Logger& logger) : CityTable(fileLoader(std::move(file)), logger) {}

CityTable::CityTable(Loader loader, log::Logger& logger) : loader_(std::move(loader)), logger_(logger), guard_(std::make_shared<Guard>(this)) {}

CityTable::~CityTable() {
    // A read that is still running ends by itself; its result is dropped. What it already posted goes with this object (Qt removes the
    // posted calls of a destroyed receiver).
    QMutexLocker lock(&guard_->m);
    guard_->owner = nullptr;
}

void CityTable::preload() const {
    if (started_) return;
    started_ = true;
    // a QThread of our own, not QThread::create or QtConcurrent (they need std::future, which MinGW's win32 thread model lacks); it is
    // not joined, like Integration::runDetached's
    class Job final : public QThread {
    public:
        Job(std::shared_ptr<Guard> g, Loader load, std::function<void(Outcome)> post) : g_(std::move(g)), load_(std::move(load)), post_(std::move(post)) {}

    private:
        void run() override {
            Outcome out;
            QElapsedTimer wall;
            wall.start();
            const qint64 cpuBefore = threadCpuMs();
            common::Result<remote::JsonCityDirectory> r = load_();
            out.ms = wall.elapsed();
            const qint64 cpuAfter = threadCpuMs();
            out.cpuMs = cpuBefore < 0 || cpuAfter < 0 ? -1 : cpuAfter - cpuBefore;
            if (r.ok()) out.table = std::make_shared<const remote::JsonCityDirectory>(std::move(r).value());
            else out.error = QString::fromStdString(r.error().code);
            QMutexLocker lock(&g_->m);
            if (g_->owner) post_(std::move(out));
        }
        std::shared_ptr<Guard> g_;
        Loader load_;
        std::function<void(Outcome)> post_;
    };
    // `post` is called only under the guard and only while the table exists, so the pointer in it is never used after the destructor
    auto post = [this](Outcome out) {
        // for support and for the weak-PC acceptance: how long the read itself took, on the worker, wall clock and CPU. A WARNING on purpose: the
        // app's log keeps warnings and above only (AppRuntime's logLevel; update_controller.cpp does the same for its update.check line). It was
        // an INFO line first and the acceptance run 50292183779 never found it. One line per run. The logger is thread-safe and outlives the
        // table; this runs under the guard, so the table (and with it the logger reference) exists.
        if (out.table) logger_.warning(QStringLiteral("phone"), QStringLiteral("event=city.list result=ready ms=%1 cpu_ms=%2").arg(out.ms).arg(out.cpuMs));
        QMetaObject::invokeMethod(const_cast<CityTable*>(this), [this, out = std::move(out)] { finish(out); }, Qt::QueuedConnection);
    };
    auto* t = new Job(guard_, loader_, std::move(post));
    QObject::connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);   // the wall keeps its turns on a weak PC
}

void CityTable::finish(const Outcome& outcome) const {
    if (outcome.table) {
        table_ = outcome.table;
        if (onReady_) onReady_();
        return;
    }
    failed_ = true;
    logger_.warning(QStringLiteral("phone"), QStringLiteral("city list: %1").arg(outcome.error));
}

QVector<remote::City> CityTable::search(const QString& query, int limit) const { return table_ ? table_->search(query, limit) : QVector<remote::City>(); }

std::optional<remote::City> CityTable::byId(int id) const { return table_ ? table_->byId(id) : std::nullopt; }

std::optional<remote::City> CityTable::nearest(double lat, double lng) const { return table_ ? table_->nearest(lat, lng) : std::nullopt; }

std::optional<int> CityTable::cityAt(double lat, double lng) const {
    if (!table_) return std::nullopt;
    if (!at_ || lat != lat_ || lng != lng_) {
        lat_ = lat;
        lng_ = lng;
        const auto city = table_->nearest(lat, lng);
        at_ = city && city->lat == lat && city->lng == lng ? std::optional<int>(city->id) : std::nullopt;
    }
    return *at_;
}

}  // namespace mithnah::integration
