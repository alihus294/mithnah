#include "integration/launcher_link.h"

#include "launcher/client/heartbeat_client.h"

#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#endif

namespace mithnah::integration {

namespace {

class SystemSignals final : public LauncherSignals {
public:
    bool underLauncher() const override { return client_.underLauncher(); }
    void beat() override { client_.beat(); }
    void healthy() override { client_.healthy(); }
    bool quitRequested() const override { return client_.quitRequested(); }
    void watchQuit(QObject* context, std::function<void()> onQuit) override {
#ifdef Q_OS_WIN
        if (!client_.quitEvent()) return;
        auto* notifier = new QWinEventNotifier(client_.quitEvent(), context);
        QObject::connect(notifier, &QWinEventNotifier::activated, context, [notifier, onQuit] {
            notifier->setEnabled(false);   // a manual-reset event stays set
            onQuit();
        });
#else
        (void)context;
        (void)onQuit;
#endif
    }

private:
    launcher::LauncherClient client_;
};

}  // namespace

std::unique_ptr<LauncherSignals> systemLauncherSignals() { return std::make_unique<SystemSignals>(); }

LauncherLink::LauncherLink(std::unique_ptr<LauncherSignals> signalsOfLauncher, QObject* parent)
    : QObject(parent), events_(std::move(signalsOfLauncher)) {
    connect(&timer_, &QTimer::timeout, this, &LauncherLink::tick);
}

void LauncherLink::start(int beatIntervalMs) {
    if (!events_->underLauncher() || timer_.isActive()) return;
    timer_.start(beatIntervalMs);
    QTimer::singleShot(0, this, &LauncherLink::tick);
    events_->watchQuit(this, [this] { onQuit(); });
}

void LauncherLink::tick() {
    events_->beat();
    if (events_->quitRequested()) onQuit();
}

void LauncherLink::onQuit() {
    if (quitSeen_) return;
    quitSeen_ = true;
    emit quitRequested();
}

void LauncherLink::reportHealthy() {
    if (healthyReported_) return;
    healthyReported_ = true;
    events_->healthy();
}

}  // namespace mithnah::integration
