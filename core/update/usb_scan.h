// USB updates (DIRECTOR-VERDICT "Updates": "the app notices a .mup on an inserted drive, verifies it and shows a large Arabic
// prompt"). This module finds and verifies; the prompt and the drive-arrival notification belong to the app.
//
// Where it looks, on each root: the root itself and a top-level "Mithnah" folder (any case), files ending in ".mup" (any case), not
// recursive, at most kMaxCandidatesPerRoot per root, size 1 byte .. kMaxPackageBytes. Symlinks are skipped.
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

/// Candidate package files on the given roots, sorted by path.
QStringList findPackageFiles(const QStringList& roots);

struct UsbCandidate {
    QString path;
    common::Result<VerifiedPackage> result = common::Error{errors::kOpenFailed, "not checked yet"};
};

struct UsbScanResult {
    std::vector<UsbCandidate> candidates;  ///< every file found, each with its verification result
    int best = -1;                         ///< index of the verified candidate with the highest version, -1 when none verified
};

/// findPackageFiles + verifyPackage on each (all checks, writes nothing). The app stages candidates[best] with stagePackage after the
/// operator confirms.
UsbScanResult scanForPackages(const QStringList& roots, const VerifyContext& ctx);

}  // namespace mithnah::update
