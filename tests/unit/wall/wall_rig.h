// A controller's whole environment over an in-memory disk and a fake clock (shared by the controller and widget tests): the config store
// loaded with a Najaf mosque, an AppState, a ThemeController; the clock's OS offset matches the mosque's zone (+3 h) so no time warning
// appears unless a test makes one.
#pragma once

#include <QtTest>

#include <memory>

#include "../slideshow/fake_paginator.h"
#include "appstate/app_state.h"
#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"
#include "theme/theme_controller.h"
#include "time/time_source.h"
#include "wall/wall_controller.h"
#include "wall_test_support.h"

namespace walltest {

using namespace mithnah;
using namespace mithnah::wall;

inline const QString kDir = QStringLiteral("/data");

/// Everything a controller needs, over an in-memory disk and a fake clock whose OS offset matches the mosque's zone (+3 h), so no
/// time warning appears unless a test makes one.
struct Rig {
    explicit Rig(common::UtcMs start, int osOffset = 10800, const config::Config& cfg = najafConfig())
        : clock(start, osOffset),
          files(disk),
          store(files, kDir, clock, [] {
              config::ConfigStoreOptions o;
              o.ensureDir = [](const QString&) { return true; };
              return o;
          }()),
          state(pager, clock) {
        // A test of the wall and not of a set clock: setUtc() moves the date here as time passing, so the judgement of a set clock (M-J plan 2.4) is off, as in 1.0.3.
        clock.setJudgesJumps(false);
        store.load();
        auto r = store.replaceAll(cfg);
        if (!r.ok()) qFatal("replaceAll failed: %s", r.error().code.c_str());
    }

    std::unique_ptr<WallController> make(time::TimeSource* shared = nullptr, bool withData = true) {
        WallControllerOptions o;
        o.osClock = &clock;
        o.config = &store;
        if (withData) o.data = data();
        o.theme = &theme;
        o.state = &state;
        o.timeSource = shared;
        o.buildTime = common::UtcMs{1767225600000LL};   // 2026-01-01
        return std::make_unique<WallController>(std::move(o));
    }

    storage::MemoryFileOps disk;
    common::FakeClock clock;
    storage::DurableFiles files;
    config::ConfigStore store;
    slideshowtest::LinePaginator pager{2};
    appstate::AppState state;
    theme::ThemeController theme;
};

inline void advance(Rig& r, WallController& c) {
    const qint64 d = c.armedDelayMs();
    QVERIFY2(d >= 1, "no timer armed");
    r.clock.advanceMs(d);
    c.tick();
}

}  // namespace walltest
