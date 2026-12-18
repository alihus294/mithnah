#include "integration/city_table.h"

#include <QFile>
#include <QMutexLocker>
#include <QThread>

namespace mithnah::integration {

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
            common::Result<remote::JsonCityDirectory> r = load_();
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
