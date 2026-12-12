// The reason line for a secrets store that cannot be used right now (the quit dialog and the PIN gates show it), built WITHOUT calling
// SecretsStore::authorize(): authorize(QString()) used to be the way to "fetch the message", but when the store became readable between
// two calls that call checked an empty PIN against the real one and counted a wrong attempt (FIX-QUEUE 4). Only queries that cannot reach
// a PIN check are used here: pinState() and retryDueInMs().
#pragma once

#include <QString>

#include "security/secrets_store.h"

namespace mithnah::shell {

/// The error code of the reason: "storage.transient" while a retry is scheduled (busy, try again shortly), else "security.unavailable".
/// A store written by a newer version also reads "security.unavailable" here: SecretsStore has no public accessor for its exact code.
const char* secretsUnavailableCode(security::SecretsStore* secrets);

/// The friendly Arabic title for that code (errors catalogue). Counts nothing, checks no PIN.
QString secretsUnavailableMessage(security::SecretsStore* secrets);

}  // namespace mithnah::shell
