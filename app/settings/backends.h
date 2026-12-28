// What the settings screens need from the rest of the application and the core does not (yet) have: the update state, the
// time-confirmation proposal of a phone, the list of connected phones, the places files can be picked from. Plain interfaces, so the
// Phase 7 wiring is a small adapter over the real objects and tests pass fakes; registerFeature_settings() installs "unavailable"
// null objects, so the screens always work (the update panel then says that updating is not set up).
//
// None of these gives a secret to the UI: no PIN hash, no device token, no pairing secret.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <optional>

#include "common/civil_date.h"
#include "common/result.h"

namespace mithnah::settings {

/// The update panel (settings, section «التحديث»). The state machine itself is Phase 7 wiring over core/update; this is what the panel shows.
struct UpdateStatus {
    enum class Phase {
        Disabled,     ///< no updater wired (or updates switched off): the panel says so and shows no button
        Idle,         ///< nothing known yet
        Checking,
        UpToDate,
        Downloading,  ///< `percent` is meaningful
        Ready,        ///< `version` is staged; installs at a quiet moment or on request
        Failed,       ///< `errorCode` is an update.* code (the panel shows its catalogue text)
    };
    /// Ready: what it still waits for, as far as the person at the settings can tell or change it. Before he asks for it only the two clock
    /// values and AutoOff, which keep the button; once he has asked, only the other two, which take its place.
    enum class Wait {
        None,           ///< nothing holds it, or what holds it is none of these: the general line stays
        ClockUnset,         ///< it does not install by itself: the wall's time is not set (R9, ruling 641)
        ClockLostAtRestart, ///< it does not install by itself: the restart would lose the time shown (ruling 567)
        AutoOff,            ///< it does not install by itself: automatic updates are switched off (ruling 716); the clock's reasons come first
        CloseSettings,  ///< only the settings are open: installed within a minute after they are closed
        AfterPrayer,    ///< a prayer window or the prayer tracker
        NotHere,        ///< this process cannot install (started without the launcher, ruling 725): no button, whoever asks; first of all reasons
    };
    Phase phase = Phase::Disabled;
    Wait wait = Wait::None;
    QString currentVersion;
    QString version;        ///< the new version (Downloading, Ready)
    QString failedVersion;  ///< a version that was rolled back here, until a newer one runs; empty: none
    int percent = 0;        ///< 0..100
    std::string errorCode;
};

class UpdateBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual UpdateStatus status() const = 0;
    virtual void checkNow() = 0;
    /// Asks for the staged update to be applied at the next quiet moment now (the wall confirmed it; the app exits with code 75 when quiet).
    virtual void installNow() = 0;
signals:
    void changed();
};

/// A pending time proposal from a paired phone (core/time TimeSource + remote/server RemoteServer::timeProposal()).
struct TimeProposalInfo {
    std::uint64_t id = 0;
    QString deviceName;
    common::CivilDateTime proposedWall;  ///< the phone's time in the mosque's zone
    common::CivilDateTime currentWall;   ///< what the wall shows now
    std::int64_t offsetMs = 0;           ///< phone minus wall, when it arrived
    /// The phone agrees with the time shown (it is in Doubt, ruling 545): confirming moves no clock, it says that the time shown is right. The
    /// panel asks that, and not «set the phone's time».
    bool ackOnly = false;
    /// What is left of the proposal's life when `current()` was called (60 s from arrival, README 4.3); the panel counts it down and re-reads it.
    std::int64_t expiresInMs = 0;
};

class TimeProposalBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual std::optional<TimeProposalInfo> current() const = 0;
    /// A key press at the wall: apply the correction. The error is shown through the error catalogue.
    virtual common::Status confirm(std::uint64_t id) = 0;
    virtual void decline(std::uint64_t id) = 0;
signals:
    /// A proposal arrived, was replaced, timed out or was answered.
    void changed();
};

/// The default backends: nothing wired.
class NullUpdateBackend final : public UpdateBackend {
public:
    UpdateStatus status() const override { return UpdateStatus(); }
    void checkNow() override {}
    void installNow() override {}
};
class NullTimeProposalBackend final : public TimeProposalBackend {
public:
    std::optional<TimeProposalInfo> current() const override { return std::nullopt; }
    common::Status confirm(std::uint64_t) override { return common::Status::failure("time.no_pending_proposal", "no backend"); }
    void decline(std::uint64_t) override {}
};

/// Everything else the settings screens ask of the environment.
struct SettingsServices {
    QString appVersion;
    QString appRevision;
    /// Where the in-app file chooser starts: the drives and folders the operator may pick from (a USB stick first). Default: mounted
    /// volumes, then the data folder.
    std::function<QStringList()> fileRoots;
    /// Phones with an open connection right now (RemoteServer::connectedDevices()); empty without a server.
    std::function<QSet<QString>()> connectedDevices;
    /// Opens Windows' date and time dialog (control.exe timedate.cpl) above the wall; false when it could not be started. Null where the app has no
    /// such dialog. The settings never start a process themselves: the feature wires the real one, tests count the calls.
    std::function<bool()> openWindowsTime;
    /// Opens Windows' own chooser of what the projector shows (DisplaySwitch.exe, as the Windows key with P); false when it could not be started. The person
    /// chooses there: the program never changes it (ruling 902). Null where there is no such chooser.
    std::function<bool()> openWindowsDisplay;
    /// The worshippers have a screen of their own now, and the way to turn the two screens round. Null: one screen.
    std::function<bool()> twoScreens;
    std::function<common::Status()> swapScreens;
    /// The maghrib of a civil date as the wall shows it (wall::prayerDayFor), for the Hijri month a correction belongs to; none without a wall.
    std::function<std::optional<common::UtcMs>(const common::CivilDate&)> maghribOn;
    /// The time was confirmed here: the wall shows it now, not at its next minute. None without a wall.
    std::function<void()> timeConfirmed;
};

}  // namespace mithnah::settings
