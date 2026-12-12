#include "shell/secrets_status.h"

#include "errors/catalogue.h"
#include "security/pin.h"
#include "storage/file_ops.h"

namespace mithnah::shell {

const char* secretsUnavailableCode(security::SecretsStore* secrets) {
    // retryDueInMs() is -1 unless the store is Retryable (a locked or unreadable file that is tried again); Broken stays -1
    return secrets->retryDueInMs() >= 0 ? storage::kErrTransient : security::kErrUnavailable;
}

QString secretsUnavailableMessage(security::SecretsStore* secrets) {
    return errors::describe(secretsUnavailableCode(secrets)).title;
}

}  // namespace mithnah::shell
