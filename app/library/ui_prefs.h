// The library's and slideshow's own small preferences, in ui-prefs.json beside the config (not in config.json: its schema has no key for
// them and it is owned by another work order; reported as an open item). Favourites and recents are lists of "kind:id" keys (the old
// picker's `tab:id` strings), the slideshow font scale is the presenter's zoom.
//
//   {"schema":1,"favourites":["dua:kumayl"],"recents":["ziyarah:ashura"],"slideshowFontScale":1.15}
// and, only when the operator turned the two screens round (ruling 902): "screensSwapped":true
//
// Parsing is total and lenient per field (a bad entry is dropped, a bad scale becomes 1.0); a file from a newer schema is read-only.
// Limits as the old picker: favourites 50, recents 8 (the old code stored 50 and showed 8).
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>

#include "common/result.h"
#include "storage/atomic_file.h"

namespace mithnah::library {

inline constexpr int kUiPrefsSchema = 1;
inline constexpr int kMaxFavourites = 50;
inline constexpr int kMaxRecents = 8;

struct UiPrefs {
    QStringList favourites;   ///< newest first
    QStringList recents;      ///< most recent first
    double fontScale = 1.0;
    bool screensSwapped = false;

    bool operator==(const UiPrefs& o) const { return favourites == o.favourites && recents == o.recents && fontScale == o.fontScale && screensSwapped == o.screensSwapped; }
};

/// The slideshow font scale rules (0.7 .. 2.0, two decimals, NaN gives 1.0); the same numbers as the slideshow module's clampFontScale.
double clampReadingScale(double v);

/// "kind:id" key of a deck.
QString deckKey(const QString& kind, const QString& id);

QByteArray serializePrefs(const UiPrefs& prefs);
/// Total: any bytes give prefs (defaults for what is wrong). `schema` (when not null) receives the file's schema number or 0.
UiPrefs parsePrefs(const QByteArray& bytes, int* schema = nullptr);
storage::Verdict judgePrefs(const QByteArray& bytes);

/// ui-prefs.json through core/storage.
class PrefsStore {
public:
    PrefsStore(storage::DurableFiles& files, QString path) : files_(files), path_(std::move(path)) {}
    /// Missing file: defaults. Unreadable: the error (the prefs stay at defaults and saving is refused until a load succeeds).
    common::Status load();
    const UiPrefs& prefs() const { return prefs_; }
    /// Applies `edit` and writes when something changed. A write failure leaves memory unchanged and returns the error.
    common::Status update(const std::function<void(UiPrefs&)>& edit);
    bool readOnly() const { return readOnly_; }
    /// Why the second copy (ui-prefs.json.last-good) was passed over by the last save (a storage error code); empty when it is up to date.
    /// A save does not fail for it (ruling 77).
    const QString& lastGoodIssue() const { return lastGoodIssue_; }

private:
    storage::DurableFiles& files_;
    QString path_;
    UiPrefs prefs_;
    bool loaded_ = false;
    bool readOnly_ = false;
    QString lastGoodIssue_;
};

}  // namespace mithnah::library
