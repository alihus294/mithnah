// "Auto" method resolution: the old defaults.js detectRegion/defaultMethodFor, driven by content/data/regions.json (inclusive lat/lng
// boxes walked in priority order; first hit wins; no hit -> the fallback method).
#pragma once

#include <QByteArray>

#include <optional>
#include <string>
#include <vector>

#include "common/result.h"

namespace mithnah::prayer {

struct Region {
    std::string id;
    std::string method;
    std::string fiqh;
    double latMin = 0;
    double latMax = 0;
    double lngMin = 0;
    double lngMax = 0;
};

class RegionTable {
public:
    /// Parses content/data/regions.json (schema "mithnah-data-regions/1"). Total: any input yields a table or an error
    /// ("regions.json" / "regions.<field>"); every region's method and the fallback must be one of the 15 concrete method ids.
    static common::Result<RegionTable> fromJson(const QByteArray& json);

    /// The first region in priority order whose box contains the point (bounds inclusive), or nothing. NaN matches no box.
    std::optional<Region> detectRegion(double lat, double lng) const;
    /// defaultMethodFor / cache.js resolveMethod: the region's method, else the fallback method.
    std::string defaultMethodFor(double lat, double lng) const;

    /// Regions in priority order.
    const std::vector<Region>& regions() const { return regions_; }
    const std::string& fallbackMethod() const { return fallbackMethod_; }

private:
    std::vector<Region> regions_;  // already in priority order
    std::string fallbackMethod_;
};

}  // namespace mithnah::prayer
