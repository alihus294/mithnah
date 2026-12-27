// What the server needs from the app and core does not have: the assembled dashboard, the current Hijri month, the reading text's size and
// "not now". The app implements it in Phase 7 (next to the wall code that computes the same values); the testhost has a fake. What changes
// state does NOT go through here: the server calls AppState and ConfigStore itself (README S13). The one exception is the reading size
// (ruling 901), because the app keeps it in its own prefs.
// Called on the main thread, synchronously; implementations must not block and must not call back into the server.
#pragma once

#include <QJsonObject>
#include <QString>

#include <optional>

namespace mithnah::remote {

struct HijriMonth {
    int year = 0;
    int month = 0;
};

class WallBridge {
public:
    virtual ~WallBridge() = default;

    /// $defs/Dashboard without `connection` (the server adds its own address). Computed from the live config on every call. Strings
    /// must fit the schema: pass names through wireText(), whose limits are tighter than the config's.
    virtual QJsonObject dashboard() const = 0;

    /// The month a correction would apply to: the month of today's date in the uncorrected calendar ("base month", README 4.1).
    /// nullopt: not known (no valid date), the phone gets `busy`.
    virtual std::optional<HijriMonth> currentHijriMonth() const = 0;

    /// The reading size of the slideshow in percent, 70 to 200 ($defs/Slideshow fontPercent).
    virtual int fontPercent() const = 0;
    /// One step larger (+1) or smaller (-1), or back to 100 % (0), exactly as the wall's own buttons: bounds, keeping and a new cut of the open
    /// deck included, which reaches the server as AppState's own change. At either end nothing happens.
    virtual void stepFont(int step) = 0;

    /// False while remote changes must wait (onboarding): every mutating command gets `busy`.
    virtual bool acceptsRemoteChanges() const = 0;
    /// True while an update is armed or the app is exiting (ruling 142): every mutating command gets `busy` with reason `restarting` and
    /// the catalogue's sentence "the screen is restarting, try again in a minute".
    virtual bool restarting() const = 0;
};

/// `text` made safe for a server-originated string of the schema: control characters dropped, cut to `maxCodePoints`.
QString wireText(const QString& text, int maxCodePoints);

}  // namespace mithnah::remote
