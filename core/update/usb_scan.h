// USB updates (DIRECTOR-VERDICT "Updates": "the app notices a .mup on an inserted drive, verifies it and shows a large Arabic
// prompt"). This module finds and verifies; the prompt and the drive-arrival notification belong to the app.
//
// Where it looks, on each root: the root itself and a top-level "Mithnah" folder (any case), files ending in ".mup" (any case), not
// recursive, at most kMaxCandidatesPerRoot per root, size 1 byte .. kMaxPackageBytes. Symlinks and names that begin with "." (the shadow
// files of macOS) are skipped and do not count. When a root holds more, ours by name come first, then the highest version in the file NAME:
// the name is a hint for the order of looking and decides nothing else.
// An empty or oversized file that is ours by its name or folder (usb_verdict.h) is reported as refused without being opened: that is what a
// copy cut short leaves behind, and the wall has to say so.
#pragma once

#include <QString>
#include <QStringList>

#include <vector>

#include "common/result.h"
#include "update/package.h"
#include "update/update_errors.h"

namespace mithnah::update {

constexpr int kMaxCandidatesPerRoot = 16;

/// Root paths of the removable drives (Windows: GetLogicalDrives + GetDriveTypeW == DRIVE_REMOVABLE, e.g. "E:/"). Not implemented on
/// other platforms (returns an empty list); tests pass roots directly. Windows path unverified until CI.
QStringList removableDriveRoots();

/// The files worth opening (the sizes above) on the given roots, sorted by path.
QStringList findPackageFiles(const QStringList& roots);

struct UsbCandidate {
    QString root;   ///< the root it was found on, as given
    QString path;
    common::Result<VerifiedPackage> result = common::Error{errors::kOpenFailed, "not checked yet"};
};

struct UsbScanResult {
    std::vector<UsbCandidate> candidates;  ///< every file found, each with its verification result
    bool capped = false;                   ///< a root held more than kMaxCandidatesPerRoot: not every file was looked at
    int best = -1;                         ///< index of the verified candidate with the highest version, -1 when none verified
};

/// verifyPackage on each of findPackageFiles (all checks, writes nothing), plus the refused files of a wrong size. The app stages candidates[best] with stagePackage after the
/// operator confirms.
UsbScanResult scanForPackages(const QStringList& roots, const VerifyContext& ctx);

}  // namespace mithnah::update
