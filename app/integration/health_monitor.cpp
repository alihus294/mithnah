#include "integration/health_monitor.h"

namespace mithnah::integration {

HealthMonitor::HealthMonitor(std::function<QStringList()> missing, QObject* parent) : QObject(parent), missing_(std::move(missing)) {
    overdue_.setSingleShot(true);
    connect(&overdue_, &QTimer::timeout, this, [this] { emit overdue(missing_()); });
    overdue_.start(kOverdueMs);
}

void HealthMonitor::recheck() {
    if (healthy_ || !missing_().isEmpty()) return;
    healthy_ = true;
    overdue_.stop();
    emit healthy();
}

}  // namespace mithnah::integration
