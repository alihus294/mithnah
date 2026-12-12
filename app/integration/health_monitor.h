// Decides when the app may call itself healthy (PHASE7-ORDERS): an update that cannot show a correct wall must fail its trial and be rolled
// back, so this is strict, and it reports once.
//
// All of: the first paint is done; content/data and content/tz are loaded; the pack index is open; the config could be read; today's prayer
// times are computed, or validly unavailable (polar guard).
// "The config could be read" means the store is not waiting for a file it cannot read (Degraded, Unavailable). A restore from a backup and a
// reset to defaults count as readable: the app works, the wall carries a warning (config_guard.h), and the damage is the disk's, not the
// version's. If a wait ends later, the app turns healthy later.
#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace mithnah::integration {

class HealthMonitor : public QObject {
    Q_OBJECT
public:
    /// When this much time passed without healthy(), overdue() tells once what is missing (for the log). The launcher's trial ends at 60 s.
    static constexpr int kOverdueMs = 45000;

    /// `missing` names what is not there yet (empty: healthy). It is asked again at every recheck(), so it must be cheap.
    explicit HealthMonitor(std::function<QStringList()> missing, QObject* parent = nullptr);

    /// Something it depends on changed.
    void recheck();
    bool isHealthy() const { return healthy_; }
    QStringList missing() const { return missing_(); }

signals:
    void healthy();
    void overdue(const QStringList& missing);

private:
    std::function<QStringList()> missing_;
    QTimer overdue_;
    bool healthy_ = false;
};

}  // namespace mithnah::integration
