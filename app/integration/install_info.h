// What the installer wrote down about the Windows firewall (packaging/nsis/mithnah.nsi): install-info.ini in the install folder, one level above
// app\ (and above app.old\): [install] firewall=ok | declined | unconfirmed | skipped.
#pragma once

#include <QString>

#include "pairing/backend.h"

namespace mithnah::integration {

/// ok: Allowed. declined, unconfirmed, skipped: Blocked (there is no rule that we know of; the pairing screen then adds what to do "if the page
/// does not open"). No file, no entry or another word: Unknown.
pairing::FirewallStatus firewallStatus(const QString& installInfoFile);
/// <folder above the exe's>/install-info.ini
QString installInfoPath();

}  // namespace mithnah::integration
