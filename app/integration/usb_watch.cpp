#include "integration/usb_watch.h"

#include "update/usb_scan.h"

namespace mithnah::integration {

UsbWatch::UsbWatch(std::function<QStringList()> roots, int pollMs, QObject* parent)
    : QObject(parent), roots_(roots ? std::move(roots) : [] { return update::removableDriveRoots(); }) {
    timer_.setInterval(pollMs);
    connect(&timer_, &QTimer::timeout, this, &UsbWatch::poll);
}

void UsbWatch::start() {
    look(true);
    timer_.start();
}

void UsbWatch::look(bool atStart) {
    const QStringList now = roots_();
    QSet<QString> current;
    QStringList fresh;
    for (const QString& r : now) {
        current.insert(r);
        if (!known_.contains(r)) fresh << r;
    }
    QStringList gone;
    for (const QString& r : qAsConst(known_))
        if (!current.contains(r)) gone << r;
    known_ = current;   // a drive taken out and put in again counts again
    if (!gone.isEmpty()) emit left(gone);
    if (!fresh.isEmpty()) emit arrived(fresh, atStart);
}

}  // namespace mithnah::integration
