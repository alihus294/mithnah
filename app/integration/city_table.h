// The offline city list for the phone (remote/server/city_directory.h), read when a phone first asks for a city and kept from then on. Most
// walls never need it, and it costs 2 MB of reading and a few MB of memory.
#pragma once

#include <QString>

#include <optional>

#include "log/logger.h"
#include "remote/server/city_directory.h"

namespace mithnah::integration {

class CityTable final : public remote::CityDirectory {
public:
    CityTable(QString file, log::Logger& logger) : file_(std::move(file)), logger_(logger) {}

    QVector<remote::City> search(const QString& query, int limit) const override;
    std::optional<remote::City> byId(int id) const override;
    std::optional<remote::City> nearest(double lat, double lng) const override;

    bool isLoaded() const { return table_.has_value(); }
    /// The city exactly at this point; nothing while the list is not loaded (it is never loaded for this).
    std::optional<int> cityAt(double lat, double lng) const;

private:
    const remote::JsonCityDirectory* table() const;

    QString file_;
    log::Logger& logger_;
    mutable bool tried_ = false;
    mutable std::optional<remote::JsonCityDirectory> table_;
    // cityAt is asked on every refresh, for the same point
    mutable double lat_ = 0, lng_ = 0;
    mutable std::optional<std::optional<int>> at_;
};

}  // namespace mithnah::integration
