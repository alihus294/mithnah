// Notices removable drives: at the start and when one is put in (decision 1). It polls the list of removable roots (GetLogicalDrives +
// GetDriveTypeW, core/update/usb_scan.h) every few seconds instead of listening for WM_DEVICECHANGE: two cheap calls, no window message
// plumbing, and the same code runs in the tests with a list they control. Nothing is read from a drive here.
#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace mithnah::integration {

class UsbWatch final : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 3000;
    /// `roots`: the removable roots now (default update::removableDriveRoots).
    explicit UsbWatch(std::function<QStringList()> roots = {}, int pollMs = kPollMs, QObject* parent = nullptr);
    /// The drives already there count as arrived.
    void start();
    /// One look (the timer's; tests call it). What it finds was put in while the app runs.
    void poll() { look(false); }
    /// The removable roots seen at the last look.
    QStringList present() const { return QStringList(known_.begin(), known_.end()); }

signals:
    /// `atStart`: already in when the watch started.
    void arrived(const QStringList& roots, bool atStart);
    /// Taken out since the last look; before `arrived` of the same look.
    void left(const QStringList& roots);

private:
    void look(bool atStart);
    std::function<QStringList()> roots_;
    QSet<QString> known_;
    QTimer timer_;
};

}  // namespace mithnah::integration
