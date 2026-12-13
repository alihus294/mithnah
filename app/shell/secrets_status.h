// The reason line for a secrets store that cannot be used right now (the quit dialog and the PIN gates show it), built WITHOUT calling
// SecretsStore::authorize(): authorize(QString()) used to be the way to "fetch the message", but when the store became readable between
// two calls that call checked an empty PIN against the real one and counted a wrong attempt (FIX-QUEUE 4). The reason comes from
// SecretsStore::unavailableCode(), which reads nothing and counts nothing.
#pragma once

#include <QString>

#include <string>

#include "security/secrets_store.h"

namespace mithnah::shell {

/// The error code of the reason, as the store keeps it: "storage.transient" while a retry is scheduled (busy, try again shortly),
/// "security.read_only" for a file written by a newer version, else "security.unavailable". Empty when the store is usable.
std::string secretsUnavailableCode(security::SecretsStore* secrets);

/// The friendly Arabic title for that code (errors catalogue); empty when the store is usable. Counts nothing, checks no PIN.
QString secretsUnavailableMessage(security::SecretsStore* secrets);

}  // namespace mithnah::shell
