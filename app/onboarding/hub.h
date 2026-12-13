// The onboarding module's shared object, a child of the main window (objectName "onboardingHub"): where the city list and the region table
// come from, loaded the first time a location screen needs them (2.2 MB of JSON: parsing at start would cost the first frame) and kept.
// Production wiring (Phase 7) sets the sources; the default looks for content/data/<name> next to the executable (open item: the
// packaging does not say yet where content/ lives at run time) and in $MITHNAH_CONTENT_DIR.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>

#include "legacy_import/city_index.h"
#include "onboarding/city_search.h"
#include "prayer/regions.h"

namespace mithnah::onboarding {

using ByteSource = std::function<QByteArray()>;

/// content/data/<fileName> found through $MITHNAH_CONTENT_DIR, <exe dir>/content, <exe dir>/../content; empty bytes when not found.
QByteArray readContentFile(const QString& relativePath);

class OnboardingHub : public QObject {
    Q_OBJECT
public:
    explicit OnboardingHub(QObject* parent = nullptr);

    ByteSource citiesSource;
    ByteSource regionsSource;

    /// The loaded list, or nullptr (then lastError() says why). A failed load is retried on the next call.
    CitySearch* cities();
    const prayer::RegionTable* regions();
    /// The same city file as a CityIndex (what core/geo's nearestPlace wants), parsed on the first confirmation that needs a name near a point.
    const legacy_import::CityIndex* cityIndex();
    QString lastError() const { return lastError_; }
    /// Drops the loaded data (tests, and a memory release after the first run if the owner wants it).
    void unload();

private:
    std::unique_ptr<CitySearch> cities_;
    std::unique_ptr<prayer::RegionTable> regions_;
    std::unique_ptr<legacy_import::CityIndex> cityIndex_;
    QString lastError_;
};

}  // namespace mithnah::onboarding
