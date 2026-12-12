// The launcher's side of the contract, in memory.
#pragma once

#include <functional>
#include <memory>

#include "integration/launcher_link.h"

namespace testutil {

struct LauncherLog {
    bool present = true;
    bool quitSet = false;
    int beats = 0;
    int healthy = 0;
    std::function<void()> onQuit;
};

class FakeLauncher final : public mithnah::integration::LauncherSignals {
public:
    explicit FakeLauncher(std::shared_ptr<LauncherLog> log) : log_(std::move(log)) {}
    bool underLauncher() const override { return log_->present; }
    void beat() override { ++log_->beats; }
    void healthy() override { ++log_->healthy; }
    bool quitRequested() const override { return log_->quitSet; }
    void watchQuit(QObject*, std::function<void()> onQuit) override { log_->onQuit = std::move(onQuit); }

private:
    std::shared_ptr<LauncherLog> log_;
};

}  // namespace testutil
