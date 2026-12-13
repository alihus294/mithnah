#include "integration/city_table.h"

#include <QFile>

namespace mithnah::integration {

const remote::JsonCityDirectory* CityTable::table() const {
    if (!tried_) {
        tried_ = true;
        QFile f(file_);
        auto r = remote::JsonCityDirectory::fromJson(f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray());
        if (r.ok()) table_.emplace(std::move(r).value());
        else logger_.warning(QStringLiteral("phone"), QStringLiteral("city list: %1").arg(QString::fromStdString(r.error().code)));
    }
    return table_ ? &*table_ : nullptr;
}

QVector<remote::City> CityTable::search(const QString& query, int limit) const {
    const auto* t = table();
    return t ? t->search(query, limit) : QVector<remote::City>();
}

std::optional<remote::City> CityTable::byId(int id) const {
    const auto* t = table();
    return t ? t->byId(id) : std::nullopt;
}

std::optional<remote::City> CityTable::nearest(double lat, double lng) const {
    const auto* t = table();
    return t ? t->nearest(lat, lng) : std::nullopt;
}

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
