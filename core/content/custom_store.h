// The operator's own duas, ziyarat and taqibat (work order 3C), moved from the old renderer's localStorage into
// %APPDATA%\Mithnah\custom-content.json so the backup covers them (DIRECTOR-VERDICT). One durable file (core/storage), written whole
// on every change.
//
// Limits (the old DuaPicker/openCustom limits, counted like JavaScript String.length = UTF-16 code units = QString::size()):
//   id "custom:..." <= 80, title <= 200, source <= 120, body <= 20,000, at most 100 items per tab. Title and body are trimmed at
//   the ends and must not be empty; no field may hold a lone UTF-16 surrogate (it would not survive the UTF-8 file). A value over a limit is REJECTED with its own error code, never cut (the old app sliced silently,
//   notes-defects.md C.12), and a full tab refuses new items instead of evicting old ones (the old save kept the first 100).
//
// Old export files (DuaPicker.jsx exportCustomDuas/importCustomDuas) are imported by importLegacyExport():
//   {format:"mithnah.custom-content", version:2, duas:[...], ziyarat:[...], taqibat:[...]}  (three tabs)
//   {format:"mithnah.custom-duas",    version:1, duas:[...]}                                (duas only; other keys ignored)
// version may be missing (the old importer never read it); any other version is refused. Each entry needs id (string starting with
// "custom:"), title_ar and body (strings); source is optional. A tab key that is present but not an array refuses the whole file.
// Ids already in the tab, and a second copy of an id inside the file, are skipped. New items go first, in file order (as the old
// import did). The outcome of every entry is reported.
//
// Text is stored as given (after the end trim): no normalisation, no stripping of marks, ZWJ/ZWNJ or bidi characters (CONVENTIONS 7).
#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <array>

#include "common/result.h"
#include "storage/atomic_file.h"

namespace mithnah::content {

// --- limits ----------------------------------------------------------------------------------------------------------------------
inline constexpr int kIdMax = 80;
inline constexpr int kTitleMax = 200;
inline constexpr int kSourceMax = 120;
inline constexpr int kBodyMax = 20000;
inline constexpr int kItemsPerTab = 100;
inline constexpr int kImportMaxBytes = 5 * 1024 * 1024;

// --- error codes (stable; 3D's catalogue maps them to Arabic) ---------------------------------------------------------------------
inline constexpr const char kErrIdInvalid[] = "content.id_invalid";          ///< empty, no "custom:" prefix, or over kIdMax
inline constexpr const char kErrTitleEmpty[] = "content.title_empty";
inline constexpr const char kErrTitleTooLong[] = "content.title_too_long";
inline constexpr const char kErrSourceTooLong[] = "content.source_too_long";
inline constexpr const char kErrBodyEmpty[] = "content.body_empty";
inline constexpr const char kErrBodyTooLong[] = "content.body_too_long";
inline constexpr const char kErrTabFull[] = "content.tab_full";              ///< the tab already holds kItemsPerTab items
inline constexpr const char kErrIdExists[] = "content.id_exists";            ///< add() with an id the tab already has
inline constexpr const char kErrNotFound[] = "content.not_found";            ///< update()/remove() of an unknown id
inline constexpr const char kErrNotLoaded[] = "content.not_loaded";          ///< no successful load(): saving would lose data
inline constexpr const char kErrImportTooLarge[] = "content.import_too_large";
inline constexpr const char kErrImportInvalid[] = "content.import_invalid";  ///< not JSON / not an export / a tab not an array
inline constexpr const char kErrImportVersion[] = "content.import_version";  ///< an export version this app does not know
inline constexpr const char kErrItemInvalid[] = "content.item_invalid";      ///< an export entry without id/title_ar/body strings,
                                                                             ///< or text with a lone UTF-16 surrogate

enum class CustomTab { Duas = 0, Ziyarat = 1, Taqibat = 2 };
inline constexpr std::array<CustomTab, 3> kCustomTabs = {CustomTab::Duas, CustomTab::Ziyarat, CustomTab::Taqibat};
/// "duas", "ziyarat", "taqibat" (the old export keys).
const char* customTabKey(CustomTab tab);

struct CustomItem {
    QString id;
    QString title;
    QString source;
    QString body;
};
inline bool operator==(const CustomItem& a, const CustomItem& b) {
    return a.id == b.id && a.title == b.title && a.source == b.source && a.body == b.body;
}

/// The default source of an operator's item (the old app's text).
QString defaultCustomSource();

/// Checks one item against the rules (title and body as given: trim first, see normalizedItem). The first failing rule's code:
/// kErrItemInvalid (lone surrogate), then id, title, source, body.
common::Status validateCustomItem(const CustomItem& item);
/// The item with title and body trimmed at the ends (JavaScript trim) and an empty source replaced by defaultCustomSource().
CustomItem normalizedItem(CustomItem item);
/// A new random id "custom:<uuid>" (QUuid, random; not derived from the clock).
QString newCustomId();

struct ImportEntry {
    enum class Outcome { Added, SkippedExisting, SkippedDuplicate, Rejected };
    CustomTab tab = CustomTab::Duas;
    int index = 0;      ///< position in the file's array of that tab
    QString id;         ///< as in the file (may be empty for an invalid entry)
    Outcome outcome = Outcome::Rejected;
    QString errorCode;  ///< for Rejected: kErrItemInvalid, kErrIdInvalid, kErrTitle*, kErrBody*, kErrSourceTooLong, kErrTabFull
};

struct ImportReport {
    QVector<ImportEntry> entries;
    int added() const;
    int skipped() const;
    int rejected() const;
};

class CustomStore {
public:
    /// `files` outlives the store; `path` is custom-content.json in an existing directory.
    CustomStore(storage::DurableFiles& files, QString path);

    /// Reads the file. Missing -> empty store. Corrupt with no good copy -> empty store (the damaged file is copied aside) and the
    /// storage error is returned for a notice; saving is allowed. Transient or other read errors -> the error, and every change is
    /// refused (kErrNotLoaded) until a later load() succeeds, in practice the next start (phase 7 ruling 13: there is no giving up
    /// here, the mosque's own texts exist nowhere else). A file from a newer app version loads read-only. Both copies missing is an empty
    /// store: unlike the config there is no daily backup of this file, so nothing could be restored.
    common::Status load();

    const QVector<CustomItem>& items(CustomTab tab) const { return tabs_[static_cast<int>(tab)]; }
    /// No change can be saved: the file is from a newer app version, or unreadable().
    bool readOnly() const { return readOnly_ || unreadable_; }
    /// The last load() found the file or its last-good copy but could not read it: the tabs are empty although texts may exist.
    bool unreadable() const { return unreadable_; }
    /// Why the second copy (custom-content.json.last-good) is not up to date (a storage error code), for the diagnostics screen; empty when
    /// all is well. A save does not fail for it (phase 7 ruling 60, as in ConfigStore) and tries it again every time. Until then the file
    /// itself, still replaced atomically, is the only current copy: if it is damaged later, changes since then are lost. No stale mark here
    /// (ruling 75): it tells the config to take a daily backup instead, and these texts have none. The old last-good is then all there is,
    /// and skipping it would lose every text to spare the operator a few old ones he can see and correct.
    QString lastGoodIssue() const { return lastGoodIssue_; }

    /// Adds a normalised, valid item at the top of the tab. Empty id -> newCustomId().
    common::Result<CustomItem> add(CustomTab tab, CustomItem item);
    /// Replaces the item with the same id, in place.
    common::Status update(CustomTab tab, CustomItem item);
    common::Status remove(CustomTab tab, const QString& id);

    /// Imports an old export file (see the file comment). The whole import is one write: on a write error nothing changes and the
    /// error is returned.
    common::Result<ImportReport> importLegacyExport(const QByteArray& bytes);

    /// The store file's bytes for these tabs (deterministic, compact JSON).
    static QByteArray serialize(const std::array<QVector<CustomItem>, 3>& tabs);
    /// The validator passed to DurableFiles (structure, types and every limit; schema above 1 -> KeepUntouched).
    static storage::Verdict judge(const QByteArray& bytes);

private:
    common::Status save(const std::array<QVector<CustomItem>, 3>& next);
    common::Status writable() const;

    storage::DurableFiles& files_;
    QString path_;
    std::array<QVector<CustomItem>, 3> tabs_;
    bool loaded_ = false;
    bool readOnly_ = false;
    bool unreadable_ = false;
    QString lastGoodIssue_;
};

}  // namespace mithnah::content
