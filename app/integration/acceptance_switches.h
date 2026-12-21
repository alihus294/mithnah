// The acceptance build's four test switches (ruling 135). This file is compiled ONLY when the build is configured with
// MITHNAH_ACCEPTANCE_BUILD=ON; the shipped exe contains none of it, not the switch names and not the loopback feed (test_int_acceptance
// checks the shipped exe for the names). Each switch is valid only together with the test hooks switch (main.cpp checks that).
//
//   clock speed N   the app's one clock runs N times faster than real time (simulated seconds per real second), from the moment of start
//   USB folder D    D counts as a removable drive that is in from the start: the same scan and checks, and the questions are answered
//                   "yes" without a person
//   feed F          the update feed is "the loopback feed": http://127.0.0.1/latest.json (and .sig), served from the folder F (or a
//                   file:// URL of it) by FolderFeedClient without any socket; packages must be named http://127.0.0.1/<file in F>
//   public key P    the update check trusts the key in file P (tools/update/keygen.py .pub, 64 hex digits) INSTEAD of the production key
#pragma once

#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

#include "common/clock.h"
#include "integration/integration.h"
#include "shell/app_runtime.h"
#include "update/http_client.h"

namespace mithnah::integration::acceptance {

struct Switches {
    std::optional<double> clockSpeed;
    QString usbDir;
    QString feed;
    QString publicKeyFile;
    bool any() const { return clockSpeed || !usbDir.isEmpty() || !feed.isEmpty() || !publicKeyFile.isEmpty(); }
};

/// Takes the four switches (each "--name value" or "--name=value") out of `args`. False with `error` set on a bad or missing value.
bool takeSwitches(QStringList& args, Switches* out, QString* error);

/// Puts them into the options. False with `error` when the key file cannot be read or the feed folder does not exist.
bool applySwitches(const Switches& s, IntegrationOptions& integration, shell::RuntimeOptions& runtime, QString* error);

/// `base` running `speed` times faster from the first read on (UTC and the wall fields; the OS offset and the monotonic time are the base's, as
/// every other timer of the app keeps real time).
class ScaledClock final : public common::Clock {
public:
    ScaledClock(const common::Clock& base, double speed);
    common::ClockReading read() const override;
    std::int64_t monotonicMs() const override { return base_.monotonicMs(); }
    /// Not real time: its UTC runs `speed` times faster than the monotonic clock, which every pair of readings would take for a set clock (M-J plan 2.2).
    bool judgesJumps() const override { return false; }

private:
    const common::Clock& base_;
    double speed_;
    std::int64_t startUtc_;
};

/// Serves http://127.0.0.1/<name> from <folder>/<name> (a plain file name only); everything else is a transport error.
class FolderFeedClient final : public update::HttpClient {
public:
    explicit FolderFeedClient(QString folder) : folder_(std::move(folder)) {}
    common::Result<void> get(const update::HttpGet& request, update::HttpSink& sink) override;

private:
    QString folder_;
};

/// The feed URL of the loopback feed.
QString loopbackFeedUrl();

}  // namespace mithnah::integration::acceptance
