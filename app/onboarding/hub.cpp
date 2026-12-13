#include "onboarding/hub.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>

namespace mithnah::onboarding {

QByteArray readContentFile(const QString& relativePath) {
    QStringList roots;
    const QString env = QString::fromLocal8Bit(qgetenv("MITHNAH_CONTENT_DIR"));
    if (!env.isEmpty()) roots << env;
    const QString exe = QCoreApplication::applicationDirPath();
    roots << exe + QStringLiteral("/content") << exe + QStringLiteral("/../content");
    for (const QString& root : roots) {
        QFile f(QDir(root).filePath(relativePath));
        if (f.open(QIODevice::ReadOnly)) return f.readAll();
    }
    return QByteArray();
}

OnboardingHub::OnboardingHub(QObject* parent) : QObject(parent) {
    setObjectName(QStringLiteral("onboardingHub"));
    citiesSource = [] { return readContentFile(QStringLiteral("data/cities.json")); };
    regionsSource = [] { return readContentFile(QStringLiteral("data/regions.json")); };
}

CitySearch* OnboardingHub::cities() {
    if (cities_) return cities_.get();
    const QByteArray bytes = citiesSource ? citiesSource() : QByteArray();
    if (bytes.isEmpty()) {
        lastError_ = QStringLiteral("onboarding.cities_missing");
        return nullptr;
    }
    auto r = CitySearch::fromJson(bytes);
    if (!r.ok()) {
        lastError_ = QString::fromStdString(r.error().code);
        return nullptr;
    }
    cities_ = std::make_unique<CitySearch>(std::move(r.value()));
    lastError_.clear();
    return cities_.get();
}

const prayer::RegionTable* OnboardingHub::regions() {
    if (regions_) return regions_.get();
    const QByteArray bytes = regionsSource ? regionsSource() : QByteArray();
    if (bytes.isEmpty()) return nullptr;
    auto r = prayer::RegionTable::fromJson(bytes);
    if (!r.ok()) return nullptr;
    regions_ = std::make_unique<prayer::RegionTable>(std::move(r.value()));
    return regions_.get();
}

const legacy_import::CityIndex* OnboardingHub::cityIndex() {
    if (cityIndex_) return cityIndex_.get();
    const QByteArray bytes = citiesSource ? citiesSource() : QByteArray();
    if (bytes.isEmpty()) return nullptr;
    auto r = legacy_import::CityIndex::fromJson(bytes);
    if (!r.ok()) return nullptr;
    cityIndex_ = std::make_unique<legacy_import::CityIndex>(std::move(r.value()));
    return cityIndex_.get();
}

void OnboardingHub::unload() {
    cities_.reset();
    regions_.reset();
    cityIndex_.reset();
}

}  // namespace mithnah::onboarding
