// The rakah tracker state machine (old PrayerTracker.jsx, rebuilt; spec-renderer-1.md "PrayerTracker").
//
// Steps: rakah 1..N, then the tasbih (Tasbih al-Zahra, content/data/tasbih.json). N is 2, 3 or 4. Presets (default rakahs): fajr 2,
// jumuah 2, maghrib 3, dhuhr 4, asr 4, isha 4. Display-only mode shows the prayer name and imam with no rakah tracking: every step
// command is then a no-op (the old keys silently moved a hidden index).
//
// Fixes over the old tracker:
//   - open clears display-only (it used to persist across opens), for the wall and for the phone alike;
//   - setting the rakahs by hand never leaves a stale prayer name: if the prayer's own count differs the prayer becomes "none"
//     (old defect: set-rakahs did not touch the name);
//   - the state is readable by the phone (snapshot()), it was blind before;
//   - choosing the prayer on open is a pure function (prayer_select.h) with the after-midnight and Friday fixes.
//
// Every command returns whether the snapshot changed, so callers broadcast only real changes. The snapshot is always schema-valid
// (remote/protocol: Tracker): closed or in the tasbih, rakah is 1..4 and prayer may be none. In the tasbih phase `rakah` stays at N.
// Plain C++ (AppState owns it and numbers the changes). Main thread only.
#pragma once

#include <QString>

#include <optional>

namespace mithnah::tracker {

enum class Prayer { Fajr, Dhuhr, Jumuah, Asr, Maghrib, Isha };

/// The protocol's names: "fajr", "dhuhr", "jumuah", "asr", "maghrib", "isha".
const char* prayerKey(Prayer prayer);
std::optional<Prayer> parsePrayer(const QString& key);
/// fajr 2, jumuah 2, maghrib 3, dhuhr 4, asr 4, isha 4.
int defaultRakahs(Prayer prayer);
/// True for 2, 3, 4.
bool validRakahs(int rakahs);

enum class Phase { Rakah, Tasbih };

struct TrackerSnapshot {
    bool open = false;
    int rakahs = 4;                       ///< 2, 3 or 4
    Phase phase = Phase::Rakah;
    int rakah = 1;                        ///< 1..rakahs (stays rakahs during the tasbih)
    bool displayOnly = false;
    std::optional<Prayer> prayer = Prayer::Dhuhr;  ///< none when the operator chose a rakah count that fits no prayer
};
bool operator==(const TrackerSnapshot& a, const TrackerSnapshot& b);
inline bool operator!=(const TrackerSnapshot& a, const TrackerSnapshot& b) { return !(a == b); }

class Tracker {
public:
    const TrackerSnapshot& snapshot() const { return snap_; }
    bool isOpen() const { return snap_.open; }

    /// Opens the tracker (first step) or, when already open, keeps the step. Always clears display-only. `prayer` applies the preset
    /// (name and rakahs); `rakahs` then applies as setRakahs does. Invalid rakahs are ignored.
    bool open(std::optional<Prayer> prayer = std::nullopt, std::optional<int> rakahs = std::nullopt);
    /// Opens as open() does, but from closed with no prayer chosen: the wall has no time to choose one by (ruling 682). The rakahs stay.
    bool openUnchosen(std::optional<int> rakahs = std::nullopt);
    /// Closes: back to the first step and tracking mode. The last prayer and rakahs stay for the next open.
    bool close();

    bool next();    ///< rakah k -> k+1, the last rakah -> tasbih; in the tasbih, nothing
    bool prev();    ///< tasbih -> the last rakah, rakah k -> k-1; at rakah 1, nothing
    bool reset();   ///< to rakah 1
    bool last();    ///< to the tasbih (End key)

    /// 2, 3 or 4 (anything else: no change). Works while closed. Back to rakah 1. A prayer whose own count differs becomes none.
    bool setRakahs(int rakahs);
    /// A preset button: the prayer and its rakahs, back to rakah 1.
    bool selectPrayer(Prayer prayer);
    /// Only while open (a closed tracker is always in tracking mode).
    bool setDisplayOnly(bool on);

private:
    bool stepsLocked() const { return !snap_.open || snap_.displayOnly; }
    void restart() {
        snap_.phase = Phase::Rakah;
        snap_.rakah = 1;
    }

    TrackerSnapshot snap_;
};

}  // namespace mithnah::tracker
