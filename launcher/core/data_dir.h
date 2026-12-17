// The data folder the launcher snapshots, restores and hands to the app as MITHNAH_DATA_DIR (launcher/README.md sections 5 and 9;
// PHASE7-RULINGS-2 rulings 229, 230). Pure C++17, no Qt, no OS: UTF-16 text in, decisions out, so the rule is unit-tested on Linux.
// UTF-16 because that is what Win32 hands the launcher and what MAX_PATH counts.
#pragma once

#include <cstddef>
#include <string>

namespace mithnah::launcher {

/// Longest accepted data folder, in UTF-16 units: `<dir>\logs\...` and the snapshot copies must stay inside MAX_PATH (260).
inline constexpr std::size_t kMaxDataDirUnits = 200;

/// Reasons of `event=launcher.refused` (the launcher then exits 2 without starting anything).
inline constexpr const char kRefuseDataDir[] = "data_dir_not_absolute";   ///< --launcher-data-dir= fails isAcceptableDataDir
inline constexpr const char kRefuseAppDataDir[] = "data_dir_forwarded";   ///< an app --data-dir would be forwarded (ruling 411, Q1c)

/// True only for a plain drive-absolute folder: an ASCII drive letter, ':', '\' or '/', then one or more segments separated by '\' or
/// '/'. Refused: empty; relative ("x", ".\x"); drive-relative ("C:x", "C:"); root-relative ("\x", "/x"); UNC ("\\s\sh"); device and
/// extended forms ("\\?\", "\\.\"); a drive root with no folder ("C:\"); an empty segment (doubled or trailing separator); a segment
/// that is only dots ("." "..") or ends in '.' or ' ' (Win32 would silently rename it); a reserved device name (CON, NUL, COM1 ...);
/// a control character, any of *?"<>|, a ':' after the drive; an unpaired surrogate; more than kMaxDataDirUnits units.
bool isAcceptableDataDir(const std::u16string& path);

/// True if this forwarded argument (already unquoted) names the app's own data folder option, in any form the app's parser may take
/// for it: "--data-dir", "--data-dir=<v>" (and the single-dash spellings, refused too at no cost). The launcher snapshots its own
/// folder, so an app that uses another one would make an update's rollback restore the wrong folder.
bool isAppDataDirArgument(const std::u16string& token);

/// Where the data folder is when no --launcher-data-dir is given.
struct DataDirChoice {
    std::u16string dir;
    const char* source;  ///< "appdata" (%APPDATA%\Mithnah) or "fallback" (<root>\data)
};

/// `%APPDATA%\Mithnah` when that whole folder passes isAcceptableDataDir, else `<root>\data` (APPDATA empty or unusable). The
/// fallback is never refused: on the product path the wall must start. Trailing separators of APPDATA are dropped first.
DataDirChoice defaultDataDir(const std::u16string& appData, const std::u16string& root);

}  // namespace mithnah::launcher
